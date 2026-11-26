#!/bin/sh
# Sheet before C (CONTRACT 10). Run from the project root: sh test.sh
# or: make test
p=0; f=0
BIN=${BIN:-bin/hamlet}
BATCH=${BATCH:-bin/hamlet-batch}

# Under make sanitize, a sanitizer report must not look like a refusal
# (exit 1) or pass unseen (UBSan carries on by default): either one
# stops the run with a code no check expects.
ASAN_OPTIONS=${ASAN_OPTIONS:-exitcode=97}
UBSAN_OPTIONS=${UBSAN_OPTIONS:-halt_on_error=1:exitcode=97}
export ASAN_OPTIONS UBSAN_OPTIONS

pass() { echo "PASS $1"; p=$((p+1)); }
fail() { echo "FAIL $1   $2"; f=$((f+1)); }

want() {
    name=$1
    exp=$2
    shift 2
    got=$("$@" 2>/dev/null)
    if [ "$got" = "$exp" ]; then
        pass "$name"
    else
        fail "$name" "want [$exp]   got [$got]"
    fi
}

# stdin is closed, so a run that should have been refused at its flags
# cannot sit waiting for commands instead.
dies() {
    name=$1
    shift
    "$@" >/dev/null 2>&1 </dev/null
    if [ $? -eq 1 ]; then
        pass "$name"
    else
        fail "$name" "(no honest death)"
    fi
}

if [ ! -x "$BIN" ]; then
    echo "test.sh: missing $BIN (run make first)" >&2
    exit 1
fi

# Defs are vendored under defs/; tests may chdir, so pin the path.
if [ -z "$HAMLET_DEFS" ]; then
    HAMLET_DEFS=$(pwd)/defs
    export HAMLET_DEFS
fi

# C28: the loader also compiles against the embedded tables.
if [ ! -f hamlet_defs_embed.h ]; then
    python3 scripts/embed_defs.py defs hamlet_defs_embed.h || {
        echo "test.sh: failed to generate hamlet_defs_embed.h" >&2
        exit 1
    }
fi

# --help prints one usage line for each form of the command and then
# says that the forms do not mix; a misuse gets the usage lines alone,
# on stderr, after its complaint.
USAGE="usage: hamlet [--seed N] [--ticks N] [--replay] [--events]
       hamlet [--seed N] [--time SEC] [--ppm PATH]
       hamlet [--seed N] (--from SEC --to SEC --every SEC | --at SEC[,SEC...])
              [--frames-out DIR] [--sheet PATH] [--drift X,Y | --drift vigil]
              [--dim F] [--max-frames N]
       hamlet [--seed N] --cycle-stats
       hamlet --plate [--seed N] (--ticks N | --days N) [--map W,H]
              [--events] [--hash] [--edition NAME] [--watch [--speed N]]
       hamlet -h | --help"
HELP="$USAGE
The forms do not mix. The first reads commands on stdin (with
--replay, input frames) and prints the state dump, then the
table of --events. The second draws one display frame. The
third dumps display frames at the times named: an index of
them on stdout, or with --frames-out in DIR beside the frames,
and a contact sheet with --sheet. The display steps four times
a second, so times less than 0.25 apart repeat a frame. The
fourth counts display cycles. The fifth is the plate: a world
of tiles from a seed, in which a founding party gathers into a
stockpile. It reads no stdin, runs for N ticks or N days of
the calendar, and prints its dump; then the state hash, a map
W columns by H rows about the founding spot, and the table of
events, each if asked for. --watch draws the map in place as
the plate runs, at N times the pace of bodies (1 to 1000)."
want help-stdout "$HELP" "$BIN" --help
want help-h      "$HELP" "$BIN" -h

dies unknown-flag "$BIN" -x
dies unknown-long "$BIN" --foo
dies operand      "$BIN" 12
dies seed-missing "$BIN" --seed
dies seed-bad     "$BIN" --seed abc
dies ticks-missing "$BIN" --ticks
dies ticks-bad    "$BIN" --ticks abc

# A leading plus is not a whole number.
dies seed-plus    "$BIN" --seed +1

# --seed -1: minus before a digit is a numeral (CONTRACT 6), out of range.
dies seed-minus   "$BIN" --seed -1
dies ticks-minus  "$BIN" --ticks -1
# N1: --ticks is capped so a huge N cannot overflow a counter.
dies ticks-cap    "$BIN" --ticks 10000001
dies time-missing "$BIN" --time
dies time-bad     "$BIN" --time abc
dies time-minus   "$BIN" --time -1
dies ppm-missing  "$BIN" --ppm
dies time-and-ticks sh -c "$BIN --seed 1 --ticks 0 --time 0"
dies stats-and-time sh -c "$BIN --seed 1 --time 0 --cycle-stats"

# Determinism: two runs, same seed and inputs, byte-identical stdout.
mkdir -p out
dir=$(mktemp -d out/test.XXXXXX)
trap 'rm -rf "$dir"' EXIT

# CONTRACT 3: a refused flag value is named on stderr, nothing is
# dumped, and the exit is 1. The largest seed is still a seed.
fv() {
    "$BIN" "$@" < /dev/null > "$dir/fv.out" 2> "$dir/fv.err"
    rc=$?
    [ "$rc" -eq 1 ] && [ ! -s "$dir/fv.out" ] &&
        [ "$(cat "$dir/fv.err")" = "$fv_want" ]
}
fv_ok=1
fv_want="hamlet: not a number: abc"; fv --seed abc || fv_ok=0
fv_want="hamlet: not a number: +1"; fv --seed +1 || fv_ok=0
fv_want="hamlet: out of range: 2147483648"; fv --seed 2147483648 || fv_ok=0
fv_want="hamlet: out of range: 10000001"; fv --ticks 10000001 || fv_ok=0
"$BIN" --seed 2147483647 --ticks 0 < /dev/null > "$dir/fv.out" 2> "$dir/fv.err"
rc=$?
if [ "$fv_ok" -eq 1 ] && [ "$rc" -eq 0 ] && [ ! -s "$dir/fv.err" ] &&
    grep -q '^seed 2147483647$' "$dir/fv.out"
then
    pass flag-refusal-voice
else
    fail flag-refusal-voice "want exit 1, no dump and the value named; seed 2147483647 accepted"
    cat "$dir/fv.err"
fi

# An over-long command line ends the run from the CLI, by name.
awk 'BEGIN { for (i = 0; i < 300; i++) printf "x"; printf "\n" }' |
    "$BIN" --seed 1 > "$dir/ll.out" 2> "$dir/ll.err"
rc=$?
if [ "$rc" -eq 1 ] && [ ! -s "$dir/ll.out" ] &&
    [ "$(cat "$dir/ll.err")" = "hamlet: line too long" ]
then
    pass line-too-long
else
    fail line-too-long "rc=$rc, want exit 1, no dump, 'hamlet: line too long'"
    cat "$dir/ll.err"
fi

# The command reader keeps its edges (request 03 rewrote it to serve
# --replay too). A command line may be 255 bytes: it is read, refused
# as unknown and skipped, and the dump is printed; 256 are too long, as
# above. A blank line is skipped and the reading goes on, and a last
# line with no newline is a command like any other. One CR at the end
# of a line is stripped, and only one: before the newline, at the end
# of the input, or as the whole line. A NUL cuts a command line short
# and the reading goes on.
awk 'BEGIN { for (i = 0; i < 255; i++) printf "x"; printf "\ncreate\n" }' |
    "$BIN" --seed 1 --ticks 0 > "$dir/l255.out" 2> "$dir/l255.err"
rc255=$?
awk 'BEGIN { for (i = 0; i < 256; i++) printf "x"; printf "\ncreate\n" }' |
    "$BIN" --seed 1 --ticks 0 > "$dir/l256.out" 2> "$dir/l256.err"
rc256=$?
printf '\n\ncreate\n\n \t \ne' | "$BIN" --seed 1 --ticks 0 > "$dir/lbl.out" 2> "$dir/lbl.err"
rc=$?
printf 'create\r\r\n' | "$BIN" --seed 1 --ticks 0 > "$dir/lcr.out" 2> /dev/null
rccr=$?
printf '\r\ncreate\r' | "$BIN" --seed 1 --ticks 0 > "$dir/lcr2.out" 2> "$dir/lcr2.err"
rccr2=$?
printf 'create\0junk\ntick\n' | "$BIN" --seed 1 --ticks 0 > "$dir/lnul.out" 2> "$dir/lnul.err"
rcnul=$?
if [ "$rccr" -eq 1 ] && grep -q '^player 0$' "$dir/lcr.out" &&
    [ "$rccr2" -eq 0 ] && [ ! -s "$dir/lcr2.err" ] &&
    grep -q '^player 3$' "$dir/lcr2.out" &&
    [ "$rcnul" -eq 0 ] && [ ! -s "$dir/lnul.err" ] &&
    grep -q '^player 3$' "$dir/lnul.out" && grep -q '^tick 1$' "$dir/lnul.out" &&
    [ "$rc255" -eq 1 ] && grep -q '^player 3$' "$dir/l255.out" &&
    [ "$(wc -c < "$dir/l255.err" | tr -d ' ')" -eq 281 ] &&
    grep -q '^hamlet: unknown command: xxxx*$' "$dir/l255.err" &&
    [ "$rc256" -eq 1 ] && [ ! -s "$dir/l256.out" ] &&
    [ "$(cat "$dir/l256.err")" = "hamlet: line too long" ] &&
    [ "$rc" -eq 0 ] && [ ! -s "$dir/lbl.err" ] &&
    grep -q '^player 3$' "$dir/lbl.out" && grep -q '^tick 1$' "$dir/lbl.out" &&
    grep -q '^3 0 1 2 6 6 5 0 0$' "$dir/lbl.out"
then
    pass reader-edges
else
    fail reader-edges "rc=$rc255/$rc256/$rc, want 255 bytes read, 256 refused, blank lines skipped and a last line with no newline run"
    cat "$dir/l256.err" "$dir/lbl.err"
fi

# quit stops the reading: a command after it does not run.
printf 'quit\ncreate\n' | "$BIN" --seed 1 --ticks 0 > "$dir/quit" 2> "$dir/quit.err"
rc=$?
if [ "$rc" -eq 0 ] && [ ! -s "$dir/quit.err" ] &&
    grep -q '^player 0$' "$dir/quit" && ! grep -q '^create ' "$dir/quit"
then
    pass quit-stops
else
    fail quit-stops "rc=$rc, a command after quit ran"
    cat "$dir/quit.err"
fi

"$BIN" --seed 1 --ticks 20 < /dev/null > "$dir/a" 2>"$dir/a.err"
rc=$?
if [ "$rc" -ne 0 ]; then
    fail determinism-run "exit $rc, stderr: $(cat "$dir/a.err")"
else
    "$BIN" --seed 1 --ticks 20 < /dev/null > "$dir/b" 2>"$dir/b.err"
    if cmp -s "$dir/a" "$dir/b"; then
        pass determinism
    else
        fail determinism "stdout differed"
        diff -u "$dir/a" "$dir/b" | sed -n '1,40p'
    fi
fi

# A different seed must not silently reproduce the same stream.
"$BIN" --seed 2 --ticks 20 < /dev/null > "$dir/c" 2>/dev/null
if cmp -s "$dir/a" "$dir/c"; then
    fail seed-differs "seed 1 and seed 2 produced identical stdout"
else
    pass seed-differs
fi

# A dump has the expected headers and an 11x11 map of # and glyphs.
if [ -s "$dir/a" ] &&
    grep -q '^seed 1$' "$dir/a" &&
    grep -q '^tick 20$' "$dir/a" &&
    grep -q '^view ' "$dir/a" &&
    grep -q '^player ' "$dir/a" &&
    grep -q '^live ' "$dir/a" &&
    grep -q '^map$' "$dir/a" &&
    grep -q '^chars$' "$dir/a" &&
    grep -q '^log$' "$dir/a"
then
    maps=$(awk '/^map$/{p=1;next} p&&/^chars$/{exit} p' "$dir/a" | wc -l)
    # wc may pad with spaces
    maps=$(echo "$maps" | tr -d ' ')
    if [ "$maps" -eq 11 ]; then
        pass dump-shape
    else
        fail dump-shape "map rows=$maps want 11"
    fi
else
    fail dump-shape "missing headers"
fi

# possess 1 at tick 0: player is 1, and @ is on the map.
printf 'possess 1\n' | "$BIN" --seed 1 --ticks 0 > "$dir/pos" 2>/dev/null
if grep -q '^player 1$' "$dir/pos" &&
    awk '/^map$/{p=1;next} p&&/^chars$/{exit} p' "$dir/pos" | grep -q '@' &&
    grep -q '^1 0 ' "$dir/pos"
then
    pass possess
else
    fail possess "expected player 1 and @ on the map"
    cat "$dir/pos"
fi

dies possess-missing  sh -c "echo possess | $BIN --seed 1 --ticks 0"
dies possess-bad      sh -c "echo 'possess foo' | $BIN --seed 1 --ticks 0"
dies possess-absent   sh -c "echo 'possess 99' | $BIN --seed 1 --ticks 0"

# create makes a new character and possesses it (id 3 at tick 0).
printf 'create\n' | "$BIN" --seed 1 --ticks 0 > "$dir/cr" 2>/dev/null
if grep -q '^player 3$' "$dir/cr" &&
    grep -q '^3 0 ' "$dir/cr" &&
    awk '/^log$/{p=1;next} p && $1=="create" && $2==3{found=1} END{exit found?0:1}' "$dir/cr"
then
    pass create
else
    fail create "expected create of id 3, player 3"
    cat "$dir/cr"
fi

dies move-without-player  sh -c "echo e | $BIN --seed 1 --ticks 0"

# Live-scene cap: the village at (0,0) stays live and does not count
# toward the 3-scene cap (default, open to Solomon's ruling).
# 6+11+11=28 east enters (3,0) with the village still held.
{
    echo create
    i=0
    while [ "$i" -lt 28 ]; do
        echo e
        i=$((i+1))
    done
} | "$BIN" --seed 1 --ticks 0 > "$dir/cap" 2>/dev/null
live=$(awk '/^live /{print; exit}' "$dir/cap")
view=$(awk '/^view /{print; exit}' "$dir/cap")
if [ "$live" = "live 4 0,0 1,0 2,0 3,0" ] && [ "$view" = "view 3 0" ]; then
    pass live-cap
else
    fail live-cap "want live 4 0,0 1,0 2,0 3,0 and view 3 0; got [$live] [$view]"
    cat "$dir/cap"
fi

# One more room evicts the oldest transient (1,0), not the village.
{
    echo create
    i=0
    while [ "$i" -lt 39 ]; do
        echo e
        i=$((i+1))
    done
} | "$BIN" --seed 1 --ticks 0 > "$dir/cap4" 2>/dev/null
live=$(awk '/^live /{print; exit}' "$dir/cap4")
view=$(awk '/^view /{print; exit}' "$dir/cap4")
if [ "$live" = "live 4 0,0 2,0 3,0 4,0" ] && [ "$view" = "view 4 0" ] &&
    awk '/^log$/{p=1;next} p && $1=="evict" && $2==1 && $3==0{
        found=1
    } END{exit found?0:1}' "$dir/cap4"
then
    if awk '/^log$/{p=1;next} p && $1=="evict" && $2==0 && $3==0{
        found=1
    } END{exit found?0:1}' "$dir/cap4"
    then
        fail evict-transient "village (0,0) was evicted"
    else
        pass evict-transient
    fi
else
    fail evict-transient "want live 4 0,0 2,0 3,0 4,0, view 4 0, evict 1 0; got [$live] [$view]"
    cat "$dir/cap4"
fi

# LRU vs FIFO: revisit (1,0), then walk south into a fourth transient
# room (1,1). LRU evicts (3,0), the least recently visited. FIFO would
# evict (1,0).
{
    echo create
    i=0
    while [ "$i" -lt 28 ]; do
        echo e
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 12 ]; do
        echo w
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 5 ]; do
        echo w
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 6 ]; do
        echo s
        i=$((i+1))
    done
} | "$BIN" --seed 1 --ticks 0 > "$dir/lru" 2>/dev/null
live=$(awk '/^live /{print; exit}' "$dir/lru")
view=$(awk '/^view /{print; exit}' "$dir/lru")
if [ "$view" = "view 1 1" ] && [ "$live" = "live 4 0,0 1,0 1,1 2,0" ] &&
    awk '/^log$/{p=1;next} p && $1=="evict" && $2==3 && $3==0{
        found=1
    } END{exit found?0:1}' "$dir/lru"
then
    if awk '/^log$/{p=1;next} p && $1=="evict" && $2==1 && $3==0{
        found=1
    } END{exit found?0:1}' "$dir/lru"
    then
        fail lru-revisit "evicted (1,0) like FIFO, not (3,0)"
    else
        pass lru-revisit
    fi
else
    fail lru-revisit "want view 1 1, live 4 0,0 1,0 1,1 2,0, evict 3 0; got [$view] [$live]"
    cat "$dir/lru"
fi


# A freshly generated scene is stamped as visited. Walk only through
# empty rooms: (1,0), (1,1), (0,1), then (0,2). LRU evicts the oldest,
# (1,0). If new rooms are not stamped, the coordinate tie-break evicts
# (0,1) instead.
{
    echo create
    i=0
    while [ "$i" -lt 6 ]; do
        echo e
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 5 ]; do
        echo e
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 6 ]; do
        echo s
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 5 ]; do
        echo s
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 6 ]; do
        echo w
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 5 ]; do
        echo w
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 6 ]; do
        echo s
        i=$((i+1))
    done
} | "$BIN" --seed 1 --ticks 0 > "$dir/fresh" 2>/dev/null
live=$(awk '/^live /{print; exit}' "$dir/fresh")
view=$(awk '/^view /{print; exit}' "$dir/fresh")
if [ "$view" = "view 0 2" ] && [ "$live" = "live 4 0,0 0,1 0,2 1,1" ] &&
    awk '/^log$/{p=1;next} p && $1=="evict" && $2==1 && $3==0{
        found=1
    } END{exit found?0:1}' "$dir/fresh"
then
    pass fresh-visit
else
    fail fresh-visit "want view 0 2, live 4 0,0 0,1 0,2 1,1, evict 1 0; got [$view] [$live]"
    cat "$dir/fresh"
fi

# Edge generation is a function of seed and coordinates: two runs that
# walk east into (1,0) match, and a regenerated (1,0) after eviction
# has the same terrain as the first visit.
{
    echo create
    i=0
    while [ "$i" -lt 6 ]; do
        echo e
        i=$((i+1))
    done
} | "$BIN" --seed 1 --ticks 0 > "$dir/east1" 2>/dev/null
{
    echo create
    i=0
    while [ "$i" -lt 6 ]; do
        echo e
        i=$((i+1))
    done
} | "$BIN" --seed 1 --ticks 0 > "$dir/east2" 2>/dev/null

if cmp -s "$dir/east1" "$dir/east2" &&
    grep -q '^view 1 0$' "$dir/east1"
then
    pass edge-stable-runs
else
    fail edge-stable-runs "two east walks into (1,0) differed or missed the view"
    diff -u "$dir/east1" "$dir/east2" | sed -n '1,40p'
fi

# Terrain of a first visit to (1,0) vs a regenerate after eviction.
# Path: 6 east into (1,0); 33 more east (3*11) into (4,0) evicts (1,0);
# 23 west (1+11+11) regenerates (1,0). The village stays live.
{
    echo create
    i=0
    while [ "$i" -lt 39 ]; do
        echo e
        i=$((i+1))
    done
    i=0
    while [ "$i" -lt 23 ]; do
        echo w
        i=$((i+1))
    done
} | "$BIN" --seed 1 --ticks 0 > "$dir/regen" 2>/dev/null

terrain() {
    awk '/^map$/{p=1;next} p&&/^chars$/{exit} p' "$1" | tr '@A-Za-z0-9' '.'
}

if grep -q '^view 1 0$' "$dir/regen"; then
    terrain "$dir/east1" > "$dir/t1"
    terrain "$dir/regen" > "$dir/t2"
    if cmp -s "$dir/t1" "$dir/t2"; then
        pass edge-stable-regen
    else
        fail edge-stable-regen "regenerated (1,0) terrain differed"
        diff -u "$dir/t1" "$dir/t2"
    fi
else
    view=$(awk '/^view /{print; exit}' "$dir/regen")
    fail edge-stable-regen "wanted view 1 0 after walking back, got $view"
    cat "$dir/regen"
fi

# Two different rooms must not share a terrain (the scene seed uses both
# coordinates). 17 east enters (2,0).
{
    echo create
    i=0
    while [ "$i" -lt 17 ]; do
        echo e
        i=$((i+1))
    done
} | "$BIN" --seed 1 --ticks 0 > "$dir/east17" 2>/dev/null
if grep -q '^view 2 0$' "$dir/east17"; then
    terrain "$dir/east17" > "$dir/t20"
    if cmp -s "$dir/t1" "$dir/t20"; then
        fail rooms-differ "(1,0) and (2,0) had the same terrain"
    else
        pass rooms-differ
    fi
else
    fail rooms-differ "17 east did not reach view 2 0"
    cat "$dir/east17"
fi

# Same sx, different sy: (1,0) vs (1,1) from the LRU walk. This dies if
# the scene seed ignores sy.
if grep -q '^view 1 1$' "$dir/lru"; then
    terrain "$dir/lru" > "$dir/t11"
    if cmp -s "$dir/t1" "$dir/t11"; then
        fail rooms-differ-sy "(1,0) and (1,1) had the same terrain"
    else
        pass rooms-differ-sy
    fi
else
    fail rooms-differ-sy "lru walk did not end at view 1 1"
fi

# Age and strength: a created character grows at age 10.
printf 'create\ntick 10\n' | "$BIN" --seed 1 --ticks 0 > "$dir/grow" 2>/dev/null
age=$(awk '/^chars$/{p=1;next} p&&/^log$/{exit} p && $1==3{print $3; exit}' "$dir/grow")
str=$(awk '/^chars$/{p=1;next} p&&/^log$/{exit} p && $1==3{print $4; exit}' "$dir/grow")
if [ "$age" = "10" ] && [ "$str" = "3" ] &&
    awk '/^log$/{p=1;next} p && $1=="grow" && $2==3{found=1} END{exit found?0:1}' "$dir/grow"
then
    pass grow
else
    fail grow "want id 3 age 10 str 3 and a grow 3 line; age=$age str=$str"
    cat "$dir/grow"
fi

# A spawn appears within 40 ticks.
"$BIN" --seed 1 --ticks 40 < /dev/null > "$dir/sp" 2>/dev/null
if awk '/^log$/{p=1;next} p && $1=="spawn"{found=1} END{exit found?0:1}' "$dir/sp"
then
    pass spawn
else
    fail spawn "no spawn line within 40 ticks"
    cat "$dir/sp"
fi

# Same-faction pairs do not fight. Founders are 0 and 1; spawn lines
# record the faction of later ids.
if awk '
    /^log$/{p=1;next}
    !p{next}
    $1=="spawn"{fac[$2]=$3}
    $1=="create"{fac[$2]=0}
    $1=="fight"{
        a=$2; b=$3
        fa=(a==1)?0:(a==2)?1:fac[a]
        fb=(b==1)?0:(b==2)?1:fac[b]
        if (fa==fb){bad=1}
    }
    END{exit bad?1:0}
' "$dir/sp"
then
    pass hostility
else
    fail hostility "a same-faction fight was logged"
    cat "$dir/sp"
fi

# NPCs never stand on the door corridors.
"$BIN" --seed 1 --ticks 200 < /dev/null > "$dir/corr" 2>/dev/null
if awk '/^chars$/{p=1;next} p&&/^log$/{exit} p && ($6==5 || $7==5){bad=1} END{exit bad?1:0}' "$dir/corr"
then
    pass no-corridor
else
    fail no-corridor "an NPC stood on a corridor tile"
    awk '/^chars$/{p=1;next} p&&/^log$/{exit} p' "$dir/corr"
fi

# Wander is not a fixed direction: some living spawned NPC has moved
# on x and some (or the same) on y from their spawn tile.
if awk '
    /^chars$/{in_ch=1;next}
    in_ch && /^log$/{in_ch=0; in_log=1; next}
    in_ch{x[$1]=$6; y[$1]=$7; ok[$1]=1}
    in_log && $1=="spawn"{sx[$2]=$4; sy[$2]=$5; sp[$2]=1}
    END{
        dx=0; dy=0
        for (id in sp) {
            if (!ok[id]) continue
            if (x[id]!=sx[id]) dx=1
            if (y[id]!=sy[id]) dy=1
        }
        exit (dx && dy)?0:1
    }
' "$dir/corr"
then
    pass wander
else
    fail wander "no spawned NPC had moved on both axes"
fi

# Village spawn cap: at most 16 living characters in (0,0).
"$BIN" --seed 1 --ticks 3000 < /dev/null > "$dir/vcap" 2>/dev/null
nv=$(awk '/^chars$/{p=1;next} p&&/^log$/{exit} p && $8==0 && $9==0{n++} END{print n+0}' "$dir/vcap")
if [ "$nv" -le 16 ] && [ "$nv" -gt 0 ]; then
    pass village-cap
else
    fail village-cap "village living count $nv, want 1..16"
fi

# possess of a character in another live room moves the view.
{
    echo create
    i=0
    while [ "$i" -lt 6 ]; do
        echo e
        i=$((i+1))
    done
} | "$BIN" --seed 1 --ticks 0 > "$dir/prepos" 2>/dev/null
vid=$(awk '/^chars$/{p=1;next} p&&/^log$/{exit} p && $8==0 && $9==0{print $1; exit}' "$dir/prepos")
if [ -z "$vid" ]; then
    fail possess-view "no living character left in the village"
else
    {
        echo create
        i=0
        while [ "$i" -lt 6 ]; do
            echo e
            i=$((i+1))
        done
        echo "possess $vid"
    } | "$BIN" --seed 1 --ticks 0 > "$dir/posview" 2>/dev/null
    if grep -q '^view 0 0$' "$dir/posview" &&
        grep -q "^player $vid\$" "$dir/posview"
    then
        pass possess-view
    else
        fail possess-view "possess $vid did not move the view to 0 0"
        cat "$dir/posview"
    fi
fi

# CR at the end of a line is stripped.
if printf 'possess 1\r\n' | "$BIN" --seed 1 --ticks 0 > "$dir/cr" 2>/dev/null &&
    grep -q '^player 1$' "$dir/cr"
then
    pass cr-strip
else
    fail cr-strip "possess 1 with CRLF did not take the character"
    cat "$dir/cr"
fi

# A bad command prints a refusal, skips, and still dumps; later
# commands still run. Exit 1.
printf 'e\npossess 1\n' | "$BIN" --seed 1 --ticks 0 > "$dir/ref" 2>"$dir/ref.err"
rc=$?
if [ "$rc" -eq 1 ] &&
    grep -q 'not possessing' "$dir/ref.err" &&
    grep -q '^seed 1$' "$dir/ref" &&
    grep -q '^map$' "$dir/ref" &&
    grep -q '^player 1$' "$dir/ref"
then
    pass refuse-keeps-dump
else
    fail refuse-keeps-dump "rc=$rc, wanted exit 1, a refusal, a dump, and possess 1"
    cat "$dir/ref.err"
    cat "$dir/ref"
fi

# C1: at 1000 ticks the ring is full and dropped events are counted.
"$BIN" --seed 1 --ticks 1000 < /dev/null > "$dir/t1000" 2>/dev/null
trunc=$(awk '/^log$/{p=1;next} p{print; exit}' "$dir/t1000")
nlog=$(awk '/^log$/{p=1;next} p && !seen{seen=1; if ($1=="log" && $2=="truncated") next} p{n++} END{print n+0}' "$dir/t1000")
ntrunc=$(printf '%s\n' "$trunc" | awk '$1=="log" && $2=="truncated" && $3+0>0{print $3; exit}')
if [ -n "$ntrunc" ] && [ "$nlog" -eq 256 ]; then
    pass log-1000
else
    fail log-1000 "want 'log truncated N' (N>0) and 256 kept lines; got [$trunc] kept=$nlog"
    awk '/^log$/{p=1} p' "$dir/t1000" | sed -n '1,8p'
fi

# Golden dump for seed 1 at 200 ticks, pinned by sha256.
gold=test/gold/seed1-ticks200.sha256
"$BIN" --seed 1 --ticks 200 < /dev/null > "$dir/goldrun" 2>/dev/null
if [ ! -f "$gold" ]; then
    fail gold-200 "missing $gold"
else
    got=$(sha256sum "$dir/goldrun" | awk '{print $1}')
    exp=$(tr -d ' \t\r\n' < "$gold")
    if [ "$got" = "$exp" ]; then
        pass gold-200
    else
        fail gold-200 "sha256 $got != $exp"
    fi
fi


# Display clock: --time 0 is cycle 1 of the starting village (seed == base).
"$BIN" --seed 1 --time 0 > "$dir/t0" 2>/dev/null
if grep -q '^base 1$' "$dir/t0" &&
    grep -q '^cycle 1$' "$dir/t0" &&
    grep -q '^seed 1$' "$dir/t0" &&
    grep -q '^tick 0$' "$dir/t0" &&
    grep -q '^time 0.000$' "$dir/t0"
then
    pass time-zero
else
    fail time-zero "unexpected frame meta"; cat "$dir/t0"
fi

# Display mode spaces the founders, so seed 1 is still on cycle 1 at 25 s.
"$BIN" --seed 1 --time 25 > "$dir/t25a" 2>/dev/null
if grep -q '^base 1$' "$dir/t25a" &&
    grep -q '^cycle 1$' "$dir/t25a" &&
    grep -q '^seed 1$' "$dir/t25a" &&
    grep -q '^tick 100$' "$dir/t25a"
then
    pass cycle-watchable
else
    fail cycle-watchable "want cycle 1 seed 1 tick 100"; cat "$dir/t25a"
fi

"$BIN" --seed 1 --time 25 > "$dir/t25b" 2>/dev/null
if cmp -s "$dir/t25a" "$dir/t25b"; then
    pass time-determinism
else
    fail time-determinism "stdout differed"
fi

# A later time must not silently stay on the same cycle tick.
"$BIN" --seed 1 --time 50 > "$dir/t50" 2>/dev/null
if cmp -s "$dir/t25a" "$dir/t50"; then
    fail time-advances "time 25 and time 50 were identical"
else
    pass time-advances
fi

# PPM still: 1920x1080 Graphite, title in the top band, log in the bottom.
"$BIN" --seed 1 --time 25 --ppm "$dir/still.ppm" > "$dir/t25ppm" 2>/dev/null
ppm_ok=0
if cmp -s "$dir/t25a" "$dir/t25ppm"; then
    python3 - "$dir/still.ppm" <<'PY'
import sys
path = sys.argv[1]
with open(path, 'rb') as f:
    magic = f.readline()
    dim = f.readline()
    maxv = f.readline()
    if magic != b'P6\n' or maxv != b'255\n':
        sys.exit('bad header')
    w, h = map(int, dim.split())
    if w != 1920 or h != 1080:
        sys.exit('size %dx%d' % (w, h))
    data = f.read()
if len(data) != w * h * 3:
    sys.exit('payload %d' % len(data))

def pix(x, y):
    o = (y * w + x) * 3
    return data[o], data[o+1], data[o+2]

if pix(0, 0) != (0xFA, 0xFA, 0xFA):
    sys.exit('bg at 0,0 is %s' % (pix(0, 0),))

accent = 0
accent_y_ok = True
for y in range(1080):
    for x in range(1920):
        if pix(x, y) == (0xC8, 0x10, 0x2E):
            accent += 1
            if y >= 280 or (480 <= x < 1440 and 280 <= y < 800):
                accent_y_ok = False
if accent < 100:
    sys.exit('title accent pixels %d' % accent)
if not accent_y_ok:
    sys.exit('accent leaked into the write-panel box')

dim = (0x5F, 0x63, 0x68)
found = False
for y in range(816, 832):
    for x in range(32, 80):
        if pix(x, y) == dim:
            found = True
            break
    if found:
        break
if not found:
    sys.exit('no log label in the bottom band')
sys.exit(0)
PY
    if [ $? -eq 0 ]; then
        ppm_ok=1
    fi
fi
if [ "$ppm_ok" -eq 1 ]; then
    pass ppm-still
else
    fail ppm-still "ppm failed checks"
fi

"$BIN" --seed 1 --time 25 --ppm "$dir/still2.ppm" > /dev/null 2>&1
if cmp -s "$dir/still.ppm" "$dir/still2.ppm"; then
    pass ppm-determinism
else
    fail ppm-determinism "ppm bytes differed"
fi


# Over 8 display hours, no cycle should die in the first 10 ticks.
"$BIN" --seed 1 --cycle-stats > "$dir/stats" 2>/dev/null
if grep -q '^cycles 192$' "$dir/stats" &&
    grep -q '^short10 0$' "$dir/stats" &&
    grep -q '^full 192$' "$dir/stats"
then
    pass cycle-stats-8h
else
    fail cycle-stats-8h "want 192/0/192"; cat "$dir/stats"
fi

# Re-seed from hamlet.seed without a rebuild; --seed still wins.
abs=$(pwd)/$BIN
mkdir -p "$dir/seedcwd"
echo 7 > "$dir/seedcwd/hamlet.seed"
( cd "$dir/seedcwd" && "$abs" --time 0 > "../fromfile" 2>/dev/null )
if grep -q '^base 7$' "$dir/fromfile" && grep -q '^seed 7$' "$dir/fromfile"
then
    pass seed-file
else
    fail seed-file "want base/seed 7"; cat "$dir/fromfile"
fi
( cd "$dir/seedcwd" && "$abs" --seed 3 --time 0 > "../fromflag" 2>/dev/null )
if grep -q '^base 3$' "$dir/fromflag" && grep -q '^seed 3$' "$dir/fromflag"
then
    pass seed-flag-wins
else
    fail seed-flag-wins "want base/seed 3"; cat "$dir/fromflag"
fi
echo abc > "$dir/seedcwd/hamlet.seed"
( cd "$dir/seedcwd" && "$abs" --time 0 > "../badfile" 2>/dev/null )
if grep -q '^base 1$' "$dir/badfile" && grep -q '^seed 1$' "$dir/badfile"
then
    pass seed-file-bad
else
    fail seed-file-bad "want fallback 1"; cat "$dir/badfile"
fi

# N49: a leading + is refused; a trailing CR is stripped.
printf '+7\n' > "$dir/seedcwd/hamlet.seed"
( cd "$dir/seedcwd" && "$abs" --time 0 > "../plusfile" 2>/dev/null )
if grep -q '^base 1$' "$dir/plusfile" && grep -q '^seed 1$' "$dir/plusfile"
then
    pass seed-file-plus
else
    fail seed-file-plus "want fallback 1"; cat "$dir/plusfile"
fi
printf '7\r\n' > "$dir/seedcwd/hamlet.seed"
( cd "$dir/seedcwd" && "$abs" --time 0 > "../crfile" 2>/dev/null )
if grep -q '^base 7$' "$dir/crfile" && grep -q '^seed 7$' "$dir/crfile"
then
    pass seed-file-cr
else
    fail seed-file-cr "want base/seed 7"; cat "$dir/crfile"
fi

# R3: a FIFO named hamlet.seed must not block, and is ignored.
mkdir -p "$dir/fifocwd"
mkfifo "$dir/fifocwd/hamlet.seed"
if timeout 2 sh -c "cd \"$dir/fifocwd\" && \"$abs\" --time 0 > \"../fiforun\" 2>/dev/null"
then
    if grep -q '^base 1$' "$dir/fiforun" && grep -q '^seed 1$' "$dir/fiforun"
    then
        pass seed-file-fifo
    else
        fail seed-file-fifo "want fallback 1"; cat "$dir/fiforun"
    fi
else
    fail seed-file-fifo "blocked or failed (status $?)"
fi

# N48: changing hamlet.seed mid-cycle takes effect at the next cycle.
hcc="cc -std=c99 -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra -Wpedantic"
case $BIN in
    *sanitize*)
        hcc="cc -std=c99 -D_POSIX_C_SOURCE=200809L -O1 -g -Wall -Wextra -Wpedantic -fsanitize=address,undefined -fno-omit-frame-pointer"
        ;;
esac
mkdir -p "$dir/cyclecwd"
defs_c=
[ -f hamlet_defs.c ] && defs_c=hamlet_defs.c
# Request 06: the world draws through hamlet_roll.c, so every harness
# that holds the world links it when it is there.
roll_c=
[ -f hamlet_roll.c ] && roll_c=hamlet_roll.c
# Request 04: hamlet.c calls the frame dump, which needs libm. A
# harness that includes hamlet.c is given both when they are there.
dump_c=
dump_l=
[ -f hamlet_dump.c ] && dump_c="hamlet_dump.c hamlet_sha256.c" && dump_l=-lm
# Request E1-01: hamlet.c calls the plate's command too, so such a
# harness is given the plate as well, with athanor's chunk.c built as
# the Makefile builds it, and the plate's tables baked in.
if [ -f hamlet_plate_cli.c ]; then
    dump_c="$dump_c hamlet_plate_cli.c hamlet_plate.c hamlet_plate_tick.c hamlet_plate_text.c hamlet_plate_matter.c hamlet_matter.c hamlet_fell.c hamlet_hinge.c hamlet_skill.c hamlet_plate_work.c hamlet_ground.c hamlet_path.c hamlet_tables.c vendor/athanor/chunk.c"
    dump_l="-DNDEBUG $dump_l"
    [ -f hamlet_tables_embed.h ] ||
        python3 scripts/embed_defs.py defs hamlet_defs_embed.h hamlet_tables_embed.h
fi

# Combat math: two trapped, willing hostiles trade blows (hp 6,
# strength 2). Both die on the third clash. The old "they rush and
# fight within 10 ticks" contract no longer holds: folk flee and
# do not hunt until aggression is high.
if $hcc -I. -o "$dir/combat" test/combat.c hamlet_world.c $roll_c $defs_c
then
    if HAMLET_DEFS="$HAMLET_DEFS" "$dir/combat"
    then
        pass combat
    else
        fail combat "trapped hostiles did not trade blows to death"
    fi
else
    fail combat "harness did not compile"
fi

if $hcc -I. -o "$dir/seed_cycle" test/seed_cycle.c hamlet_view.c hamlet_world.c $roll_c $defs_c
then
    hcyc=$(pwd)/$dir/seed_cycle
    if ( cd "$dir/cyclecwd" && "$hcyc" )
    then
        pass seed-file-cycle
    else
        fail seed-file-cycle "harness exit $?"
    fi
else
    fail seed-file-cycle "harness did not compile"
fi

# D1: gold sha of the 25 s PPM, palette-only, and the four frame mutants.
goldppm=test/gold/seed1-time25.ppm.sha256
"$BIN" --seed 1 --time 25 --ppm "$dir/still.ppm" > /dev/null 2>&1
if [ ! -f "$goldppm" ]; then
    fail ppm-gold "missing $goldppm"
else
    got=$(sha256sum "$dir/still.ppm" | awk '{print $1}')
    exp=$(tr -d ' \t\r\n' < "$goldppm")
    if [ "$got" = "$exp" ]; then
        pass ppm-gold
    else
        fail ppm-gold "sha256 $got != $exp"
    fi
fi

# Palette, grid origin, log ink (kills magenta border, moved grid, blank log).
# The gold already kills a host name painted into the header.
if python3 - "$dir/still.ppm" <<'PY'
import sys
path = sys.argv[1]
roles = {
    (0xFA, 0xFA, 0xFA),
    (0xEE, 0xEE, 0xEF),
    (0xD0, 0xD0, 0xD4),
    (0x20, 0x21, 0x24),
    (0x00, 0x55, 0xC3),
    (0xC8, 0x10, 0x2E),
    (0x2E, 0x6E, 0x32),
    (0x5F, 0x63, 0x68),
}
with open(path, 'rb') as f:
    if f.readline() != b'P6\n':
        sys.exit('magic')
    dim = f.readline()
    if f.readline() != b'255\n':
        sys.exit('maxv')
    w, h = map(int, dim.split())
    data = f.read()
if w != 1920 or h != 1080 or len(data) != w * h * 3:
    sys.exit('size')

def pix(x, y):
    o = (y * w + x) * 3
    return data[o], data[o+1], data[o+2]

for y in range(h):
    for x in range(w):
        if pix(x, y) not in roles:
            sys.exit('non-graphite at %d,%d %s' % (x, y, pix(x, y)))

# Grid origin is a wall (border). A 124 px shift would land on bg.
if pix(696, 176) != (0xD0, 0xD0, 0xD4):
    sys.exit('grid origin %s' % (pix(696, 176),))

# Log body (below the "log" label) must have fg ink.
fg = (0x20, 0x21, 0x24)
found = False
for y in range(836, 1056):
    for x in range(32, 800):
        if pix(x, y) == fg:
            found = True
            break
    if found:
        break
if not found:
    sys.exit('blank log body')
sys.exit(0)
PY
then
    pass ppm-palette
else
    fail ppm-palette "ppm palette/grid/log checks failed"
fi

# Kind glyphs (not faction letters) on the batch map.
"$BIN" --seed 1 --ticks 0 < /dev/null > "$dir/glyphs" 2>/dev/null
map=$(awk '/^map$/{p=1;next} /^chars$/{exit} p' "$dir/glyphs")
if printf '%s\n' "$map" | grep -q '@' &&
   ! printf '%s\n' "$map" | grep -q 'A' &&
   ! printf '%s\n' "$map" | grep -q 'B'
then
    pass map-kind-glyphs
else
    fail map-kind-glyphs "want kind glyph @, not faction letters"; printf '%s\n' "$map"
fi

# Over 8 display hours, both factions should usually last the cycle
# and not be wiped in the first 50 ticks.
if $hcc -I. -o "$dir/faction_cycle" test/faction_cycle.c hamlet_view.c hamlet_world.c $roll_c $defs_c
then
    if HAMLET_DEFS="$HAMLET_DEFS" "$dir/faction_cycle" > "$dir/faction_cycle.out"
    then
        pass faction-cycle-8h
    else
        fail faction-cycle-8h "survival thresholds not met"; cat "$dir/faction_cycle.out"
    fi
else
    fail faction-cycle-8h "harness did not compile"
fi

# Lexicon tables load from defs/ and resolve names to ids.
# C27/N105/N106 refuse cases run inside the harness before the good load.
if $hcc -I. -o "$dir/defs_load" test/defs_load.c hamlet_defs.c
then
    if HAMLET_DEFS="$HAMLET_DEFS" HAMLET_TEST_TMP="$dir/defs_bad" "$dir/defs_load"
    then
        pass defs-load
    else
        fail defs-load "harness exit $?"
    fi
else
    fail defs-load "harness did not compile"
fi

# N108: a kind name of exactly 32 characters is refused at the name,
# with the name; 31 characters load. N110: an over-long line names
# its file, in each of the seven tables. One good load per process,
# so each case is its own run.
for m in name32 name31 longline; do
    case $m in
        name32) name=defs-name-32 ;;
        name31) name=defs-name-31 ;;
        *) name=defs-line-file ;;
    esac
    if [ ! -x "$dir/defs_load" ]; then
        fail "$name" "harness did not compile"
    elif HAMLET_DEFS="$HAMLET_DEFS" HAMLET_TEST_TMP="$dir/defs_bad" \
        "$dir/defs_load" "$m"
    then
        pass "$name"
    else
        fail "$name" "harness exit $?"
    fi
done

# N107: needs cap at 100; hunger at the cap does no damage.
if $hcc -I. -o "$dir/need_cap" test/need_cap.c hamlet_world.c $roll_c hamlet_defs.c
then
    if HAMLET_DEFS="$HAMLET_DEFS" "$dir/need_cap"
    then
        pass need-cap
    else
        fail need-cap "hunger cap or starvation-damage check failed"
    fi
else
    fail need-cap "harness did not compile"
fi

# C28: embedded defs load with no path, no $HAMLET_DEFS, and no defs/ in cwd.
absbin=$(CDPATH= cd -- "$(dirname "$BIN")" && pwd)/$(basename "$BIN")
absdir=$(CDPATH= cd -- "$dir" && pwd)
mkdir -p "$absdir/emptycwd"
if ( cd "$absdir/emptycwd" && env -u HAMLET_DEFS "$absbin" --seed 1 --ticks 0 < /dev/null > "$absdir/embed.out" )
then
    if grep -q '^seed 1$' "$absdir/embed.out" && grep -q '^tick 0$' "$absdir/embed.out"
    then
        pass defs-embed
    else
        fail defs-embed "dump missing seed/tick"; cat "$absdir/embed.out"
    fi
else
    fail defs-embed "binary exited without defs/ in cwd"
fi

# N115: every source the Makefile builds compiles without a warning
# under the build's flags.
wok=1
: > "$dir/warn.err"
for src in $(sed -n 's/^SRC = //p' Makefile) \
    $(sed -n 's/^BATCH_SRC = \([^ ]*\).*/\1/p' Makefile); do
    $hcc -I. -Werror -c -o "$dir/warn.o" "$src" 2>> "$dir/warn.err" || wok=0
done
if [ "$wok" -eq 1 ] && [ ! -s "$dir/warn.err" ]; then
    pass build-no-warnings
else
    fail build-no-warnings "the build warns"
    sed -n '1,12p' "$dir/warn.err"
fi

# N109: nothing in the files vigil links may end the process. Two
# views of the same law: no call spelled in the source (a space before
# the parenthesis counts), and no such symbol wanted by the objects.
# The probe line shows the pattern can match, and a missing file or a
# failed compile fails, so a clean result is a real one.
lib="hamlet_world.c hamlet_view.c hamlet_defs.c $roll_c"
ends='(die|exit|_Exit|abort|assert)[[:space:]]*\('
libok=1
: > "$dir/exits"
printf 'x = die ("y");\n' > "$dir/exit.probe"
grep -q -E "$ends" "$dir/exit.probe" || libok=0
for src in $lib; do
    [ -s "$src" ] || libok=0
    grep -n -E "$ends" "$src" >> "$dir/exits"
    [ $? -eq 1 ] || libok=0
    if cc -std=c99 -D_POSIX_C_SOURCE=200809L -O2 -c -o "$dir/lib.o" "$src" \
        2> /dev/null && nm -u "$dir/lib.o" > "$dir/lib.sym"
    then
        awk '{ print $NF }' "$dir/lib.sym" | grep -x -E \
            '_?exit|_Exit|quick_exit|abort|__assert_fail|__assert' \
            >> "$dir/exits" && libok=0
    else
        libok=0
    fi
done
if [ "$libok" -eq 1 ]; then
    pass no-exit-in-lib
else
    fail no-exit-in-lib "library code can end the process"
    cat "$dir/exits"
fi

# N109: a broken world invariant stops the world; it does not end the
# process. No command script can break one, so test/world_error.c sets
# a trap in the world's public fields and lets the script on stdin
# spring it through the CLI's own batch tail.
#   werr_run MODE SCRIPT          run one mode; stdout, stderr and $rc kept
#   werr_ok STDERR HEAD ROWS      exit 1, exactly STDERR on stderr (it
#                                 ends in the reason), a dump that opens
#                                 with HEAD (which holds the frozen tick
#                                 and the error line in its place) and
#                                 has ROWS map rows
werr_run() {
    printf '%b' "$2" | "$dir/world_error" "$1" > "$dir/we.out" 2> "$dir/we.err"
    rc=$?
}
werr_ok() {
    nhead=$(printf '%s\n' "$2" | wc -l | tr -d ' ')
    rows=$(awk '/^map$/{p=1;next} p&&/^chars$/{exit} p' "$dir/we.out" | wc -l | tr -d ' ')
    [ "$rc" -eq 1 ] &&
        [ "$(cat "$dir/we.err")" = "$1" ] &&
        [ "$(sed -n "1,${nhead}p" "$dir/we.out")" = "$2" ] &&
        [ "$rows" -eq "$3" ] &&
        grep -q '^chars$' "$dir/we.out" &&
        grep -q '^log$' "$dir/we.out"
}
werr_show() {
    echo "rc=$rc"
    cat "$dir/we.err"
    sed -n '1,10p' "$dir/we.out"
}

if $hcc -I. -o "$dir/world_error" test/world_error.c hamlet_world.c $roll_c hamlet_view.c $defs_c $dump_c $dump_l
then
    # The village is regenerated with every actor slot taken. A later
    # look still dumps, and the dump still says why.
    werr_run actors 'w\nlook\n'
    if werr_ok 'hamlet: world stopped: out of actors' 'seed 1
tick 6
view 1 0
player 3
live 2 0,0 1,0
error out of actors
map' 11 && [ "$(grep -c '^error out of actors$' "$dir/we.out")" -eq 2 ]
    then
        pass world-error-actors
    else
        fail world-error-actors "want exit 1 and 'error out of actors' in both dumps"
        werr_show
    fi

    # Every scene slot is a transient and the village needs one.
    werr_run slot 'w\n'
    if werr_ok 'hamlet: world stopped: no scene slot' 'seed 1
tick 6
view 1 0
player 3
live 4 1,0 5,5 6,6 7,7
error no scene slot
map' 11
    then
        pass world-error-slot
    else
        fail world-error-slot "want exit 1 and 'error no scene slot' in the dump"
        werr_show
    fi

    # The view scene is not loaded: the dump has no map rows to print.
    # Nothing stores this stop (a reader finds it), and it holds all
    # the same: possessing a villager would bring the view back.
    werr_run view 'create\npossess 1\ne\ntick 5\n'
    if werr_ok 'hamlet: world stopped: view scene missing' 'seed 1
tick 0
view 9 9
player 0
live 1 0,0
error view scene missing
map
chars' 0
    then
        pass world-error-view
    else
        fail world-error-view "want exit 1, 'error view scene missing' and an empty map"
        werr_show
    fi

    # A world that init left zeroed has no scene at all, and says so.
    werr_run blank 'create\ntick 3\n'
    if werr_ok 'hamlet: world stopped: world not initialised' 'seed 0
tick 0
view 0 0
player 0
live 0
error world not initialised
map
chars' 0
    then
        pass world-error-blank
    else
        fail world-error-blank "want exit 1 and 'error world not initialised'"
        werr_show
    fi

    # Once stopped, the world stays stopped: no new character, no
    # tick, no step, no possession. Commands are still read and
    # checked, so a bad one is still refused, and the reason for the
    # stop comes last on stderr.
    werr_run sticky 'w\ncreate\ntick 50\ne\npossess 1063\ne x\npossess abc\ntick 1 2\nbogus\n'
    at=$(awk '/^chars$/{p=1;next} p&&/^log$/{exit} p && $1==3{print $6, $7, $8, $9}' "$dir/we.out")
    if werr_ok 'hamlet: unexpected operand: x
hamlet: not a number: abc
hamlet: unexpected operand: 2
hamlet: unknown command: bogus
hamlet: world stopped: no scene slot' 'seed 1
tick 6
view 1 0
player 3
live 4 1,0 5,5 6,6 7,7
error no scene slot
map' 11 && [ "$at" = "0 5 1 0" ]
    then
        pass world-error-sticky
    else
        fail world-error-sticky "the world changed after the error; player at [$at]"
        werr_show
    fi

    # The display path: a stopped world is the title-only frame until
    # the cycle boundary, and the next cycle starts clean.
    for m in title reroll; do
        if "$dir/world_error" "$m" < /dev/null > /dev/null 2> "$dir/ve.err"
        then
            pass "view-error-$m"
        else
            fail "view-error-$m" "harness exit $?: $(cat "$dir/ve.err")"
        fi
    done

    # --time/--ppm on a stopped world: the PPM is still written (the
    # same bytes as the title-only frame of no view at all), the frame
    # meta still prints, the reason goes to stderr, and the exit is 1.
    "$dir/world_error" titleppm "$dir/title.ppm" < /dev/null > /dev/null 2>&1
    "$dir/world_error" show "$dir/stopped.ppm" < /dev/null \
        > "$dir/ve.out" 2> "$dir/ve.err"
    rc=$?
    if [ "$rc" -eq 1 ] &&
        [ "$(cat "$dir/ve.err")" = "hamlet: world stopped: out of actors" ] &&
        [ "$(cat "$dir/ve.out")" = "base 1
cycle 1
seed 1
tick 106
time 37.500" ] &&
        [ -s "$dir/title.ppm" ] && cmp -s "$dir/title.ppm" "$dir/stopped.ppm"
    then
        pass view-error-exit
    else
        fail view-error-exit "rc=$rc, want exit 1, the reason, the meta and a title-only PPM"
        cat "$dir/ve.err" "$dir/ve.out"
    fi

    # R01-1: a failed load is retried (and logged) once per cycle
    # boundary, not on every seek. vigil seeks every frame.
    mkdir -p "$dir/nodefs"
    HAMLET_DEFS="$dir/nodefs" "$dir/world_error" nodefs "$HAMLET_DEFS" \
        < /dev/null > /dev/null 2> "$dir/vn.err"
    rc=$?
    tries=$(grep -c 'categories.txt' "$dir/vn.err")
    if [ "$rc" -eq 0 ] && [ "$tries" -eq 3 ]; then
        pass view-defs-retry
    else
        fail view-defs-retry "rc=$rc, $tries failed loads, want rc 0 and 3"
        grep -v 'categories.txt' "$dir/vn.err" | sed -n '1,4p'
    fi
else
    for name in world-error-actors world-error-slot world-error-view \
        world-error-blank world-error-sticky view-error-title \
        view-error-reroll view-error-exit view-defs-retry
    do
        fail "$name" "harness did not compile"
    done
fi

# The same honesty when the tables do not load. --time used to print
# the meta of an empty world and exit 0, and --cycle-stats never
# returned: it retried the load for ever.
mkdir -p "$dir/nodefs"
HAMLET_DEFS="$dir/nodefs" "$BIN" --seed 1 --time 0 > "$dir/nd.out" 2> "$dir/nd.err"
rc=$?
if [ "$rc" -eq 1 ] && grep -q '^hamlet: failed to load defs$' "$dir/nd.err" &&
    [ "$(cat "$dir/nd.out")" = "base 1
cycle 1
seed 0
tick 0
time 0.000" ]
then
    pass time-defs-fail
else
    fail time-defs-fail "rc=$rc, want exit 1, 'failed to load defs' and the meta"
    sed -n '1,4p' "$dir/nd.err"
fi
# R01-3: with no tables, --ppm writes nothing (a title-only file would
# pass for a frame).
rm -f "$dir/nd.ppm"
HAMLET_DEFS="$dir/nodefs" "$BIN" --seed 1 --time 5 --ppm "$dir/nd.ppm" \
    > /dev/null 2> "$dir/nd.err"
rc=$?
if [ "$rc" -eq 1 ] && [ ! -e "$dir/nd.ppm" ] &&
    grep -q '^hamlet: failed to load defs$' "$dir/nd.err"
then
    pass ppm-defs-fail
else
    fail ppm-defs-fail "rc=$rc, want exit 1, 'failed to load defs' and no PPM"
fi
HAMLET_DEFS="$dir/nodefs" timeout 5 "$BIN" --seed 1 --cycle-stats \
    > "$dir/ns.out" 2> "$dir/ns.err"
rc=$?
if [ "$rc" -eq 1 ] && [ ! -s "$dir/ns.out" ] &&
    grep -q '^hamlet: failed to load defs$' "$dir/ns.err"
then
    pass stats-defs-fail
else
    fail stats-defs-fail "rc=$rc (124 is a hang), want exit 1 and 'failed to load defs'"
    sed -n '1,4p' "$dir/ns.err"
fi

# The former exit sites no public call can reach, called directly.
if $hcc -I. -o "$dir/world_static" test/world_static.c $roll_c $defs_c
then
    for m in evict kind; do
        if HAMLET_DEFS="$HAMLET_DEFS" "$dir/world_static" "$m" 2> "$dir/ws.err"
        then
            pass "world-error-$m"
        else
            fail "world-error-$m" "harness exit $?: $(cat "$dir/ws.err")"
        fi
    done
else
    for name in world-error-evict world-error-kind; do
        fail "$name" "harness did not compile"
    done
fi

# The third such site: a raw log line over its cap is cut, marked and
# kept. A line is made from an event's numbers and no event can reach
# the cap, so test/log_cut.c calls the renderer with a smaller one.
if $hcc -I. -o "$dir/log_cut" test/log_cut.c $roll_c $defs_c
then
    if HAMLET_DEFS="$HAMLET_DEFS" "$dir/log_cut" 2> "$dir/lc.err"
    then
        pass log-cut
    else
        fail log-cut "harness exit $?: $(cat "$dir/lc.err")"
    fi
else
    fail log-cut "harness did not compile"
fi

# Request 02: every log event has a structured record beside its raw
# line. test/log_events.c reads the records as any reader of the log
# would, through the public header; each mode is one law.
if $hcc -I. -o "$dir/log_events" test/log_events.c hamlet_world.c $roll_c hamlet_view.c $defs_c
then
    for m in fields known resume follow wording; do
        if HAMLET_DEFS="$HAMLET_DEFS" "$dir/log_events" "$m" 2> "$dir/le.err"
        then
            pass "log-$m"
        else
            fail "log-$m" "harness exit $?"
            sed -n '1,4p' "$dir/le.err"
        fi
    done
else
    for m in fields known resume follow wording; do
        fail "log-$m" "harness did not compile"
    done
fi

# --events prints the ring's records after the dump: a header line of
# column names, then one tab-separated line per event, oldest first.
#   ev_split FILE       the dump goes to FILE.dump and the events
#                       section, header first, to FILE.ev
#   ev_run NAME FLAGS   run with --events and the commands on stdin,
#                       split the output of $dir/NAME, keep $rc
#   ev_walk STEP        the script of a walk: create, then 39 steps
EVHDR=$(printf 'seq\ttick\tverb\tsubj\tobj\tsubj_faction\tobj_faction\tsubj_kind\tobj_kind\tsx\tsy\tx\ty')
ev_split() {
    awk -v hdr="$EVHDR" '$0 == hdr { exit } { print }' "$1" > "$1.dump"
    awk -v hdr="$EVHDR" '$0 == hdr { p = 1 } p' "$1" > "$1.ev"
}
ev_run() {
    evn=$dir/$1
    shift
    "$BIN" "$@" --events > "$evn" 2> "$evn.err"
    rc=$?
    ev_split "$evn"
}
ev_walk() {
    echo create
    i=0
    while [ "$i" -lt 39 ]; do
        echo "$1"
        i=$((i+1))
    done
}

# Known answers. A create at tick 0 is one row: seq 0, tick 0, id 3,
# faction 0, no object, kind folk, scene 0 0, tile 5 5. A refused
# command does not hide the table (exit 1, the same row), nor does
# leaving out --ticks, nor a quit (and the create after it does not
# run). An empty ring is the header alone. A create after five ticks
# carries tick 5, the tick already completed, and names the dump's
# player.
printf '%s\n' "$EVHDR" > "$dir/ev0.want"
{
    printf '%s\n' "$EVHDR"
    printf '0\t0\tcreate\t3\t0\t0\t-1\tfolk\t-\t0\t0\t5\t5\n'
} > "$dir/ev1.want"
printf 'create\n' > "$dir/ev1.in"
printf 'bogus\ncreate\n' > "$dir/ev2.in"
evok=1
ev_run ev0 --seed 1 --ticks 0 < /dev/null
[ "$rc" -eq 0 ] && [ ! -s "$dir/ev0.err" ] &&
    cmp -s "$dir/ev0.ev" "$dir/ev0.want" || evok=0
ev_run ev1 --seed 1 --ticks 0 < "$dir/ev1.in"
[ "$rc" -eq 0 ] && [ ! -s "$dir/ev1.err" ] &&
    cmp -s "$dir/ev1.ev" "$dir/ev1.want" || evok=0
ev_run ev2 --seed 1 --ticks 0 < "$dir/ev2.in"
[ "$rc" -eq 1 ] && cmp -s "$dir/ev2.ev" "$dir/ev1.want" || evok=0
ev_run ev4 --seed 1 < "$dir/ev1.in"
[ "$rc" -eq 0 ] && cmp -s "$dir/ev4.ev" "$dir/ev1.want" || evok=0
printf 'create\nquit\ncreate\n' > "$dir/ev5.in"
ev_run ev5 --seed 1 --ticks 0 < "$dir/ev5.in"
[ "$rc" -eq 0 ] && cmp -s "$dir/ev5.ev" "$dir/ev1.want" || evok=0
ev_run ev6 --seed 1 --ticks 5 < "$dir/ev1.in"
pl=$(awk '$1 == "player" { print $2 }' "$dir/ev6.dump")
cr=$(awk -F'\t' '$3 == "create"' "$dir/ev6.ev" | cut -f2-)
[ -n "$pl" ] && [ "$pl" -gt 0 ] &&
    [ "$cr" = "$(printf '5\tcreate\t%s\t0\t0\t-1\tfolk\t-\t0\t0\t5\t5' "$pl")" ] || evok=0
if [ "$evok" -eq 1 ]; then
    pass events-known
else
    fail events-known "want the header, then one create row"
    cat "$dir/ev1.err"
    sed -n '1,4p' "$dir/ev1.ev"
fi

# The dump is as it was without the flag, and the table comes once,
# after the last dump, even when a look printed a dump before it.
printf 'create\nlook\ne\n' > "$dir/ev3.in"
"$BIN" --seed 1 --ticks 0 < "$dir/ev1.in" > "$dir/ev1.plain" 2> /dev/null
"$BIN" --seed 1 --ticks 0 < "$dir/ev3.in" > "$dir/ev3.plain" 2> /dev/null
ev_run ev3 --seed 1 --ticks 0 < "$dir/ev3.in"
if [ -s "$dir/ev1.plain" ] && cmp -s "$dir/ev1.dump" "$dir/ev1.plain" &&
    [ "$(grep -c '^seed 1$' "$dir/ev3.plain")" -eq 2 ] &&
    cmp -s "$dir/ev3.dump" "$dir/ev3.plain" &&
    [ "$(grep -c -x -F "$EVHDR" "$dir/ev3")" -eq 1 ]
then
    pass events-dump
else
    fail events-dump "the dump changed, or the table is not once after it"
fi

# Each row is its log line again. Rebuilt from the columns, the rows
# are the dump's log lines, one for one, and seq runs on from the
# number of events the ring dropped: for a ring that has not wrapped
# (200 ticks), one that has (1,000 ticks, 256 rows), one exactly full
# and one that has dropped its first event, and two walks. Seed 9
# logs its 256th event at tick 164 and its 257th at tick 165 (found
# by search; a change to the random draws needs a new pair).
# The columns the log line does not hold are checked for shape on
# every row: tick never goes back and is no later than the dump's;
# only a fight has an object, of the other faction; only an evict
# lacks a subject and a tile; every kind is folk; and where nobody
# left the village every scene is 0 0.
# The walks' rows outside the village are known. The evict is logged
# by step 39 before its tick, with no subject, object, kinds or tile,
# and names the scene evicted. The walker, id 3, grows at ticks 10,
# 20 and 30, one scene further each time.
#   ev_rows NAME    0 if NAME.ev and NAME.dump agree line for line
#   ev_shape NAME V 0 if every row of NAME.ev has the shape above;
#                   V is 1 where nobody left the village
ev_shape() {
    awk -F'\t' -v village="$2" \
        -v now="$(awk '$1 == "tick" { print $2; exit }' "$dir/$1.dump")" '
        NR == 1 { next }
        $2 < last || $2 > now { bad = 1 }
        { last = $2 }
        village && ($10 != 0 || $11 != 0) { bad = 1 }
        $3 == "evict" {
            if ($4 != 0 || $5 != 0 || $6 != -1 || $7 != -1 ||
                $8 != "-" || $9 != "-" || $12 != -1 || $13 != -1) bad = 1
            next
        }
        $4 <= 0 || ($6 != 0 && $6 != 1) || $8 != "folk" { bad = 1 }
        $12 < 0 || $12 > 10 || $13 < 0 || $13 > 10 { bad = 1 }
        $3 == "fight" {
            if ($5 <= $4 || $7 != 1 - $6 || $9 != "folk") bad = 1
            next
        }
        $5 != 0 || $7 != -1 || $9 != "-" { bad = 1 }
        END { exit (bad || NR < 2) ? 1 : 0 }' "$dir/$1.ev"
}
ev_rows() {
    awk '/^log$/ { p = 1; next } p' "$dir/$1.dump" > "$dir/$1.log"
    drop=$(awk 'NR == 1 && $1 == "log" && $2 == "truncated" { print $3 }' "$dir/$1.log")
    awk 'NR == 1 && $1 == "log" && $2 == "truncated" { next } { print }' \
        "$dir/$1.log" > "$dir/$1.lines"
    awk -F'\t' 'NR == 1 { next }
        $3 == "spawn" { print $3, $4, $6, $12, $13; next }
        $3 == "fight" { print $3, $4, $5; next }
        $3 == "evict" { print $3, $10, $11; next }
        { print $3, $4 }' "$dir/$1.ev" > "$dir/$1.rebuilt"
    [ -s "$dir/$1.lines" ] && cmp -s "$dir/$1.lines" "$dir/$1.rebuilt" &&
        awk -F'\t' -v first="${drop:-0}" '
            NR > 1 && $1 != first + NR - 2 { bad = 1 }
            END { exit bad ? 1 : 0 }' "$dir/$1.ev"
}
ev_walk e > "$dir/evE.in"
ev_walk w > "$dir/evW.in"
ev_run ev200 --seed 1 --ticks 200 < /dev/null
ev_run ev1000 --seed 1 --ticks 1000 < /dev/null
ev_run ev256 --seed 9 --ticks 164 < /dev/null
ev_run ev257 --seed 9 --ticks 165 < /dev/null
ev_run evE --seed 1 --ticks 0 < "$dir/evE.in"
ev_run evW --seed 1 --ticks 0 < "$dir/evW.in"
evict_e=$(awk -F'\t' '$3 == "evict"' "$dir/evE.ev" | cut -f2-)
evict_w=$(awk -F'\t' '$3 == "evict"' "$dir/evW.ev" | cut -f2-)
want_e=$(printf '38\tevict\t0\t0\t-1\t-1\t-\t-\t1\t0\t-1\t-1')
want_w=$(printf '38\tevict\t0\t0\t-1\t-1\t-\t-\t-1\t0\t-1\t-1')
grow_e=$(awk -F'\t' '$3 == "grow" && $4 == 3' "$dir/evE.ev" | cut -f2-)
grow_w=$(awk -F'\t' '$3 == "grow" && $4 == 3' "$dir/evW.ev" | cut -f2-)
want_ge=$(printf '%s\tgrow\t3\t0\t0\t-1\tfolk\t-\t%s\t0\t%s\t5\n' \
    10 1 4 20 2 3 30 3 2)
want_gw=$(printf '%s\tgrow\t3\t0\t0\t-1\tfolk\t-\t%s\t0\t%s\t5\n' \
    10 -1 6 20 -2 7 30 -3 8)
ev_nrows() {
    awk 'END { print NR - 1 }' "$dir/$1.ev"
}
if ev_rows ev200 && [ -z "$drop" ] && ev_shape ev200 1 &&
    ev_rows ev1000 && [ -n "$drop" ] && ev_shape ev1000 1 &&
    [ "$(ev_nrows ev1000)" -eq 256 ] &&
    ev_rows ev256 && [ -z "$drop" ] && ev_shape ev256 1 &&
    [ "$(ev_nrows ev256)" -eq 256 ] &&
    ev_rows ev257 && [ "$drop" = 1 ] && ev_shape ev257 1 &&
    [ "$(ev_nrows ev257)" -eq 256 ] &&
    ev_rows evE && ev_shape evE 0 && ev_rows evW && ev_shape evW 0 &&
    [ "$evict_e" = "$want_e" ] && [ "$evict_w" = "$want_w" ] &&
    [ "$grow_e" = "$want_ge" ] && [ "$grow_w" = "$want_gw" ]
then
    pass events-rows
else
    fail events-rows "rows do not rebuild the dump's log lines, or a column is wrong"
    sed -n '1,4p' "$dir/ev200.ev"
    printf '%s\n%s\n%s\n%s\n' "$evict_e" "$evict_w" "$grow_e" "$grow_w"
    printf 'rows: ev256 %s ev257 %s\n' "$(ev_nrows ev256)" "$(ev_nrows ev257)"
fi

# Request 02, criterion 5: every line of the section has 13
# tab-separated columns, and two runs are byte-identical.
evok=1
for n in ev0 ev1 ev200 ev1000 ev256 ev257 evE evW; do
    awk -F'\t' 'NF != 13 { bad = 1 } END { exit (bad || NR == 0) ? 1 : 0 }' \
        "$dir/$n.ev" || evok=0
done
if [ "$evok" -eq 1 ]; then
    pass events-columns
else
    fail events-columns "a line of the events section does not have 13 columns"
fi
ev_run ev200b --seed 1 --ticks 200 < /dev/null
ev_run evEb --seed 1 --ticks 0 < "$dir/evE.in"
if [ -s "$dir/ev200.ev" ] && cmp -s "$dir/ev200" "$dir/ev200b" &&
    [ -s "$dir/evE.ev" ] && cmp -s "$dir/evE" "$dir/evEb"
then
    pass events-determinism
else
    fail events-determinism "two runs with --events differed"
fi

# The display path prints no dump, so the table has nothing to
# follow: --events is refused there, by name, and nothing is written.
evref="hamlet: --events cannot be combined with --time, --ppm or --cycle-stats"
ev_ref() {
    "$BIN" "$@" < /dev/null > "$dir/er.out" 2> "$dir/er.err"
    [ $? -eq 1 ] && [ ! -s "$dir/er.out" ] &&
        [ "$(cat "$dir/er.err")" = "$evref" ]
}
if ev_ref --seed 1 --events --time 0 &&
    ev_ref --seed 1 --events --ppm "$dir/er.ppm" && [ ! -e "$dir/er.ppm" ] &&
    ev_ref --seed 1 --cycle-stats --events
then
    pass events-refused
else
    fail events-refused "want exit 1, no output and the refusal by name"
    cat "$dir/er.err"
fi

# Kinds other than folk, a kind the tables do not have, a name that
# needs escaping, and a world that has stopped: no script can make
# these, so test/events_cli.c edits a world's public fields and
# prints through the CLI's own code.
# names: a caged pair is made tabula_rasa (kind 0) and a kind the
# tables lack. Both grow at tick 10 and clash at tick 11. A kind
# prints by name, as "-" where the record has none and as "-?" where
# the tables do not know it (no name begins with "-"). In a name,
# control bytes, DEL and backslash print as a backslash and three
# octal digits (CONTRACT 14); space, "~" and bytes from 0x80 up print
# as they are.
# stopped: the view scene of a world is unloaded after a create. The
# batch tail prints the dump, then the table all the same, and exits
# 1 with the reason.
if $hcc -I. -o "$dir/events_cli" test/events_cli.c hamlet_world.c $roll_c hamlet_view.c $defs_c $dump_c $dump_l
then
    HAMLET_DEFS="$HAMLET_DEFS" "$dir/events_cli" names > "$dir/en.out" 2> "$dir/en.err"
    rc=$?
    {
        printf '%s\n' "$EVHDR"
        printf '0\t10\tgrow\t1\t0\t0\t-1\ttabula_rasa\t-\t0\t0\t2\t2\n'
        printf '1\t10\tgrow\t2\t0\t1\t-1\t-?\t-\t0\t0\t3\t2\n'
        printf '2\t11\tfight\t1\t2\t0\t1\ttabula_rasa\t-?\t0\t0\t2\t2\n'
        printf 'a\\011b\\134c\\177d\\001e f\\037g~h\200i\377\n'
    } > "$dir/en.want"
    if [ "$rc" -eq 0 ] && cmp -s "$dir/en.out" "$dir/en.want"; then
        pass events-names
    else
        fail events-names "rc=$rc, the table of the caged pair is not as worked out"
        cat "$dir/en.err"
        cat "$dir/en.out"
    fi

    HAMLET_DEFS="$HAMLET_DEFS" "$dir/events_cli" stopped < /dev/null \
        > "$dir/es" 2> "$dir/es.err"
    rc=$?
    ev_split "$dir/es"
    if [ "$rc" -eq 1 ] &&
        [ "$(cat "$dir/es.err")" = "hamlet: world stopped: view scene missing" ] &&
        grep -q '^error view scene missing$' "$dir/es.dump" &&
        cmp -s "$dir/es.ev" "$dir/ev1.want"
    then
        pass events-stopped
    else
        fail events-stopped "rc=$rc, want the dump, the table and exit 1 with the reason"
        cat "$dir/es.err"
        sed -n '1,4p' "$dir/es.ev"
    fi
else
    fail events-names "harness did not compile"
    fail events-stopped "harness did not compile"
fi

# Request 03: the input queue in core. test/input_queue.c stands where
# a keyboard bridge stands: it queues commands with hamlet_input and
# runs frames with hamlet_input_tick; each mode is one law.
#   bounds   criterion 2: the 33rd command is turned away and counted;
#            empty, all-space, 256-byte and ';' commands are turned
#            away, and so are ".", a CR and any byte outside 0x20..0x7e
#   worlds   criterion 3: commands queued on one world never show in
#            another (Audit N62)
#   ticks    criterion 4: exact tick deltas per frame, and how many
#            commands each frame refused (N61); look, quit and
#            tick N over 600 are refused in a frame
#   record   the text a frame leaves; init clears all of it
#   lines    a bad replay line queues nothing and runs no frame
#   stopped  a frame on a stopped world returns 0 and applies nothing
#   view     a view's display clock does not apply the queue
#   batch    the batch command keeps tick's own bound of 10,000,000
#   replay   criterion 5: seeds 1..10, 200 mixed frames each, replayed
#            from their texts on a fresh world: the same dump and the
#            same bytes
# A frame's look must not print, so a mode that writes to stdout fails.
iq_modes="bounds worlds ticks record lines stopped view batch replay"
if $hcc -I. -o "$dir/input_queue" test/input_queue.c hamlet_world.c $roll_c hamlet_view.c $defs_c
then
    for m in $iq_modes; do
        HAMLET_DEFS="$HAMLET_DEFS" "$dir/input_queue" "$m" "$dir" \
            > "$dir/iq.out" 2> "$dir/iq.err"
        rc=$?
        if [ "$rc" -eq 0 ] && [ ! -s "$dir/iq.out" ]; then
            pass "input-$m"
        else
            fail "input-$m" "harness exit $rc, $(wc -c < "$dir/iq.out" | tr -d ' ') bytes on stdout"
            grep '^input_queue:' "$dir/iq.err" | sed -n '1,4p'
        fi
    done
else
    for m in $iq_modes; do
        fail "input-$m" "harness did not compile"
    done
fi

# --replay reads stdin as a replay log: one input frame a line, its
# commands joined by ';', and a blank line or "." for a frame with
# none. The dump follows, as after a command script.
#   rp_run NAME FLAGS   run with --replay and the log on stdin; stdout
#                       goes to $dir/NAME, stderr to $dir/NAME.err, and
#                       the exit code to $rc
#   rp_tick NAME        the tick in that dump; rp_player, the player
#   rp_at NAME ID       "x y sx sy" of a character in that dump
rp_run() {
    rpn=$dir/$1
    shift
    "$BIN" "$@" --replay > "$rpn" 2> "$rpn.err"
    rc=$?
}
rp_tick() {
    awk '$1 == "tick" { print $2; exit }' "$dir/$1"
}
rp_player() {
    awk '$1 == "player" { print $2; exit }' "$dir/$1"
}
rp_at() {
    awk -v id="$2" '/^chars$/ { p = 1; next } p && /^log$/ { exit }
        p && $1 == id { print $6, $7, $8, $9 }' "$dir/$1"
}

# Known answers. A create, two idle frames (a "." and a blank line), a
# frame of two steps north and a `tick 5` come to 10 ticks, with
# character 3 two tiles north of the centre. A frame runs its commands
# as the batch CLI would and adds a tick only where none of them took
# one, so the same session written out as commands gives the same
# dump, byte for byte.
printf 'create\n.\n\nn;n\ntick 5\n' > "$dir/rk.in"
printf 'create\ntick\ntick\ntick\nn\nn\ntick 5\n' > "$dir/rk.cmds"
rp_run rk --seed 1 < "$dir/rk.in"
"$BIN" --seed 1 < "$dir/rk.cmds" > "$dir/rk.plain" 2> /dev/null
if [ "$rc" -eq 0 ] && [ ! -s "$dir/rk.err" ] &&
    [ "$(rp_tick rk)" = 10 ] && [ "$(rp_player rk)" = 3 ] &&
    [ "$(rp_at rk 3)" = "5 3 0 0" ] &&
    [ -s "$dir/rk.plain" ] && cmp -s "$dir/rk" "$dir/rk.plain"
then
    pass replay-known
else
    fail replay-known "rc=$rc, want tick 10, player 3 at 5 3 and the dump of the same commands"
    cat "$dir/rk.err"
    sed -n '1,4p' "$dir/rk"
fi

# Criterion 6: the harness writes each seed's 200-frame session as a
# log, with its own dump of the world it ended in; --replay on that
# log gives that dump. The sessions hold refused commands, so the exit
# is 1 and stderr has one line for each of them, as many as the
# harness counted, and nothing else. The same log with CRLF line ends
# gives the same dump: frame 120 is 8,191 bytes, the longest a frame
# can be, and still fits with its CR.
rhok=1
for s in 1 2 3 4 5 6 7 8 9 10; do
    HAMLET_DEFS="$HAMLET_DEFS" "$dir/input_queue" emit "$s" "$dir/rh.log" \
        "$dir/rh.dump" > "$dir/rh.meta" 2> /dev/null || rhok=0
    want=$(awk '$1 == "refused" { print $2 }' "$dir/rh.meta" 2> /dev/null)
    rp_run rh --seed "$s" < "$dir/rh.log"
    [ "$rc" -eq 1 ] && [ -s "$dir/rh.dump" ] && cmp -s "$dir/rh" "$dir/rh.dump" &&
        [ -n "$want" ] && [ "$want" -gt 0 ] &&
        [ "$(wc -l < "$dir/rh.err" | tr -d ' ')" = "$want" ] &&
        [ "$(wc -l < "$dir/rh.log" | tr -d ' ')" = 200 ] || rhok=0
    rp_run rhc --seed "$s" < "$dir/rh.log.crlf"
    [ "$rc" -eq 1 ] && cmp -s "$dir/rhc" "$dir/rh.dump" &&
        cmp -s "$dir/rhc.err" "$dir/rh.err" || rhok=0
done
if [ "$rhok" -eq 1 ]; then
    pass replay-harness
else
    fail replay-harness "--replay on a session's log is not the harness's dump (last seed $s, rc=$rc)"
    sed -n '1,4p' "$dir/rh.err"
fi

# A frame refuses what it cannot do and the run goes on: the dump is
# printed and the exit is 1, as for a refused command on stdin.
#   rp_ref LOG STDERR TICK PLAYER   0 if that log on seed 1 exits 1
#                                   with exactly STDERR and one dump
# A move with nobody possessed is refused and its frame still ticks.
# A look prints no dump of its own; a quit does not stop the reading;
# a tick may ask for 600 ticks and no more; and a refused command does
# not spoil the rest of its frame.
rp_ref() {
    printf '%b' "$1" > "$dir/rr.in"
    rp_run rr --seed 1 < "$dir/rr.in"
    [ "$rc" -eq 1 ] && [ "$(cat "$dir/rr.err")" = "$2" ] &&
        [ "$(grep -c '^seed 1$' "$dir/rr")" -eq 1 ] &&
        [ "$(rp_tick rr)" = "$3" ] && [ "$(rp_player rr)" = "$4" ]
}
printf 'tick 600\n' > "$dir/r600.in"
rp_run r600 --seed 1 < "$dir/r600.in"
if [ "$rc" -eq 0 ] && [ ! -s "$dir/r600.err" ] && [ "$(rp_tick r600)" = 600 ] &&
    rp_ref 'n\n' 'hamlet: not possessing' 1 0 &&
    rp_ref 'look\n' 'hamlet: look ignored in a frame' 1 0 &&
    rp_ref 'look now\n' 'hamlet: unexpected operand: now' 1 0 &&
    rp_ref 'quit\ncreate\n' 'hamlet: quit ignored in a frame' 2 3 &&
    rp_ref 'quit now\ncreate\n' 'hamlet: unexpected operand: now' 2 3 &&
    rp_ref 'tick 601\n' 'hamlet: out of range: 601' 1 0 &&
    rp_ref 'create;dance;n\n' 'hamlet: unknown command: dance' 1 3 &&
    [ "$(rp_at rr 3)" = "5 4 0 0" ] &&
    rp_ref 'n;look;quit;tick abc\n\ncreate\n' 'hamlet: not possessing
hamlet: look ignored in a frame
hamlet: quit ignored in a frame
hamlet: not a number: abc' 3 3
then
    pass replay-refused
else
    fail replay-refused "rc=$rc, want exit 1, the refusal by name, one dump and the run carried on"
    cat "$dir/rr.err"
    sed -n '1,4p' "$dir/rr"
fi

# A line that is not a frame is named, by its number and its text, and
# ends the replay: the frames before it stand, nothing of the line
# itself is applied (not even the commands before its fault), the
# lines after it do not run, the dump is printed and the exit is 1.
#   rp_bad LOG STDERR TICK PLAYER
# An empty command; the idle mark as a command; 33 commands; and a tab
# inside a command, which is printed escaped, as a backslash is
# (CONTRACT 14). A NUL would cut the line short, hide behind it, or
# pass for an empty line: such a line is refused under its own name.
rp_bad() {
    printf '%b' "$1" > "$dir/rb.in"
    rp_run rb --seed 1 < "$dir/rb.in"
    [ "$rc" -eq 1 ] && [ "$(cat "$dir/rb.err")" = "$2" ] &&
        [ "$(grep -c '^seed 1$' "$dir/rb")" -eq 1 ] &&
        [ "$(rp_tick rb)" = "$3" ] && [ "$(rp_player rb)" = "$4" ]
}
many=$(awk 'BEGIN { for (i = 0; i < 33; i++) printf "%stick", i ? ";" : "" }')
if rp_bad 'create\nn;;e\ncreate\n' 'hamlet: bad frame at line 2: n;;e' 1 3 &&
    [ "$(grep -c '^create ' "$dir/rb")" -eq 1 ] &&
    rp_bad 'create;n;\n' 'hamlet: bad frame at line 1: create;n;' 0 0 &&
    rp_bad '\n.\nn;.\n' 'hamlet: bad frame at line 3: n;.' 2 0 &&
    rp_bad "\\n$many\\n" "hamlet: bad frame at line 2: $many" 1 0 &&
    rp_bad 'tick\t5\n' 'hamlet: bad frame at line 1: tick\0115' 0 0 &&
    rp_bad 'n;;\\\\\001\n' 'hamlet: bad frame at line 1: n;;\134\134\001' 0 0 &&
    rp_bad 'create\0junk\n' 'hamlet: NUL byte at line 1' 0 0 &&
    rp_bad 'create\0\ncreate\n' 'hamlet: NUL byte at line 1' 0 0 &&
    rp_bad '\0create\n' 'hamlet: NUL byte at line 1' 0 0 &&
    rp_bad '.\n\0\n' 'hamlet: NUL byte at line 2' 1 0
then
    pass replay-bad-line
else
    fail replay-bad-line "rc=$rc, want exit 1, the bad line named and the dump of the frames before it"
    cat "$dir/rb.err"
    sed -n '1,4p' "$dir/rb"
fi

# The longest line a frame can be is 8,191 bytes, with or without a CR
# after it: one of padding alone is an idle frame, and 32 commands of
# 255 bytes (`tick`, spaces, `1`) are 32 ticks. A longer line ends the
# run as an over-long command line does: by name, exit 1 and no dump,
# whatever came before it.
#   rp_long FILE   0 if that log is refused as too long
rp_long() {
    rp_run rl --seed 1 < "$dir/$1"
    [ "$rc" -eq 1 ] && [ ! -s "$dir/rl" ] &&
        [ "$(cat "$dir/rl.err")" = "hamlet: line too long" ]
}
awk 'BEGIN { for (i = 0; i < 8191; i++) printf " "; printf "\n" }' > "$dir/rl.pad"
awk 'BEGIN { for (i = 0; i < 8192; i++) printf " "; printf "\n" }' > "$dir/rl.pad1"
awk 'BEGIN { for (i = 0; i < 8192; i++) printf "x"; printf "\n" }' > "$dir/rl.x"
awk 'BEGIN { printf "create\n"; for (i = 0; i < 9000; i++) printf "x"; printf "\n" }' > "$dir/rl.late"
rl_full() {
    awk -v eol="$1" 'BEGIN {
        for (k = 0; k < 32; k++) {
            if (k) printf ";"
            printf "tick"
            for (i = 0; i < 250; i++) printf " "
            printf "1"
        }
        printf "%s", eol }'
}
rl_full '\n' > "$dir/rl.full"
rl_full '\r\n' > "$dir/rl.fullcr"
rlok=1
[ "$(wc -c < "$dir/rl.full" | tr -d ' ')" = 8192 ] || rlok=0
rp_run rl --seed 1 < "$dir/rl.pad"
[ "$rc" -eq 0 ] && [ ! -s "$dir/rl.err" ] && [ "$(rp_tick rl)" = 1 ] || rlok=0
rp_run rl --seed 1 < "$dir/rl.full"
[ "$rc" -eq 0 ] && [ ! -s "$dir/rl.err" ] && [ "$(rp_tick rl)" = 32 ] || rlok=0
rp_run rl --seed 1 < "$dir/rl.fullcr"
[ "$rc" -eq 0 ] && [ ! -s "$dir/rl.err" ] && [ "$(rp_tick rl)" = 32 ] || rlok=0
if [ "$rlok" -eq 1 ] && rp_long rl.pad1 && rp_long rl.x && rp_long rl.late; then
    pass replay-long-line
else
    fail replay-long-line "rc=$rc, want 8,191 bytes run as a frame and 8,192 refused as too long"
    cat "$dir/rl.err"
fi

# How the log is read. No line is no frame: the dump is the one of a
# run with no commands. A last line with no newline is a frame, and a
# CR at its end is stripped as before a newline. A blank line is an
# idle frame here, where a blank command line is nothing, and so is a
# line that is only a CR; and "." is an unknown command without the
# flag.
rdok=1
rp_run rd0 --seed 1 --ticks 0 < /dev/null
"$BIN" --seed 1 --ticks 0 < /dev/null > "$dir/rd0.plain" 2> /dev/null
[ "$rc" -eq 0 ] && [ -s "$dir/rd0" ] && cmp -s "$dir/rd0" "$dir/rd0.plain" || rdok=0
printf 'create' > "$dir/rd1.in"
rp_run rd1 --seed 1 < "$dir/rd1.in"
[ "$rc" -eq 0 ] && [ "$(rp_tick rd1)" = 1 ] && [ "$(rp_player rd1)" = 3 ] || rdok=0
printf 'create\r' > "$dir/rd3.in"
rp_run rd3 --seed 1 < "$dir/rd3.in"
[ "$rc" -eq 0 ] && [ ! -s "$dir/rd3.err" ] && cmp -s "$dir/rd3" "$dir/rd1" || rdok=0
printf 'create\r\n\r\n' > "$dir/rd4.in"
rp_run rd4 --seed 1 < "$dir/rd4.in"
[ "$rc" -eq 0 ] && [ ! -s "$dir/rd4.err" ] && [ "$(rp_tick rd4)" = 2 ] &&
    [ "$(rp_player rd4)" = 3 ] || rdok=0
printf '\n \t \n . \n.\n' > "$dir/rd2.in"
rp_run rd2 --seed 1 < "$dir/rd2.in"
[ "$rc" -eq 0 ] && [ ! -s "$dir/rd2.err" ] && [ "$(rp_tick rd2)" = 4 ] || rdok=0
"$BIN" --seed 1 --ticks 0 < "$dir/rd2.in" > "$dir/rd2.plain" 2> "$dir/rd2.perr"
[ $? -eq 1 ] && [ "$(rp_tick rd2.plain)" = 0 ] &&
    [ "$(cat "$dir/rd2.perr")" = "hamlet: unknown command: .
hamlet: unknown command: ." ] || rdok=0
if [ "$rdok" -eq 1 ]; then
    pass replay-reads
else
    fail replay-reads "an empty log, a last line with no newline or a blank line was read wrongly"
    cat "$dir/rd2.err"
fi

# --replay beside the other flags. --ticks runs first: three idle
# frames after --ticks 5 end at tick 8, and a create in a frame then is
# stamped tick 5. Without --seed the seed is 1, as for commands.
# --events prints its table after the replay's dump, whatever the exit
# code is to be: also after a frame that refused a command and after a
# bad line. The display path reads no stdin, so --replay is refused
# there, by name, and nothing is written.
rpref="hamlet: --replay cannot be combined with --time, --ppm or --cycle-stats"
rp_flag() {
    "$BIN" "$@" < /dev/null > "$dir/rf.out" 2> "$dir/rf.err"
    [ $? -eq 1 ] && [ ! -s "$dir/rf.out" ] &&
        [ "$(cat "$dir/rf.err")" = "$rpref" ]
}
rfok=1
printf '.\n.\n.\n' > "$dir/rf1.in"
rp_run rf1 --seed 1 --ticks 5 < "$dir/rf1.in"
[ "$rc" -eq 0 ] && [ "$(rp_tick rf1)" = 8 ] || rfok=0
"$BIN" --seed 1 --ticks 8 < /dev/null > "$dir/rf1.plain" 2> /dev/null
cmp -s "$dir/rf1" "$dir/rf1.plain" || rfok=0
printf 'create\n' > "$dir/rf2.in"
"$BIN" --seed 1 --ticks 5 --replay --events < "$dir/rf2.in" > "$dir/rf2" 2> "$dir/rf2.err"
[ $? -eq 0 ] || rfok=0
ev_split "$dir/rf2"
rp_run rf3 --seed 1 --ticks 5 < "$dir/rf2.in"
cr=$(awk -F'\t' '$3 == "create"' "$dir/rf2.ev" | cut -f2-3)
[ -s "$dir/rf3" ] && cmp -s "$dir/rf2.dump" "$dir/rf3" &&
    [ "$(rp_tick rf3)" = 6 ] && [ "$cr" = "$(printf '5\tcreate')" ] &&
    [ "$(sed -n '1p' "$dir/rf2.ev")" = "$EVHDR" ] || rfok=0
"$BIN" --replay < "$dir/rk.in" > "$dir/rf4" 2> /dev/null
[ $? -eq 0 ] && [ -s "$dir/rk" ] && cmp -s "$dir/rf4" "$dir/rk" || rfok=0
printf '.\ncreate\n' > "$dir/rf5.in"
"$BIN" --ticks 3 --replay < "$dir/rf5.in" > "$dir/rf5" 2> /dev/null
[ $? -eq 0 ] && [ "$(rp_tick rf5)" = 5 ] && grep -q '^seed 1$' "$dir/rf5" || rfok=0
printf 'create;dance\n' > "$dir/rf6.in"
"$BIN" --seed 1 --replay --events < "$dir/rf6.in" > "$dir/rf6" 2> "$dir/rf6.err"
rc=$?
ev_split "$dir/rf6"
[ "$rc" -eq 1 ] && [ "$(cat "$dir/rf6.err")" = "hamlet: unknown command: dance" ] &&
    cmp -s "$dir/rf6.ev" "$dir/ev1.want" || rfok=0
printf 'create\nn;;e\n' > "$dir/rf7.in"
"$BIN" --seed 1 --replay --events < "$dir/rf7.in" > "$dir/rf7" 2> "$dir/rf7.err"
rc=$?
ev_split "$dir/rf7"
[ "$rc" -eq 1 ] && [ "$(cat "$dir/rf7.err")" = "hamlet: bad frame at line 2: n;;e" ] &&
    cmp -s "$dir/rf7.ev" "$dir/ev1.want" || rfok=0
if [ "$rfok" -eq 1 ] &&
    rp_flag --seed 1 --replay --time 0 &&
    rp_flag --seed 1 --replay --ppm "$dir/rf.ppm" && [ ! -e "$dir/rf.ppm" ] &&
    rp_flag --seed 1 --cycle-stats --replay
then
    pass replay-flags
else
    fail replay-flags "want --ticks first, the table after the dump, and the display path refused by name"
    cat "$dir/rf.err"
fi

# --replay on a world that has stopped: no log can make one, so
# test/replay_cli.c unloads a world's view scene after a create frame
# and hands stdin to the CLI's own replay tail. The frames apply
# nothing and are not read (the unknown command in them draws no
# complaint), idle ones included; the dump and the table are printed
# all the same, and the exit is 1 with the reason. The lines are still
# read and judged: a bad one is named, ends the replay, and the reason
# for the stop still comes last.
if $hcc -I. -o "$dir/replay_cli" test/replay_cli.c hamlet_world.c $roll_c hamlet_view.c $defs_c $dump_c $dump_l
then
    printf 'create;dance\nn\n.\n\ntick 5\n' > "$dir/rs.in"
    printf 'create\nn;;e\ndance\n' > "$dir/rs2.in"
    HAMLET_DEFS="$HAMLET_DEFS" "$dir/replay_cli" stopped < "$dir/rs2.in" \
        > "$dir/rs2" 2> "$dir/rs2.err"
    rc2=$?
    HAMLET_DEFS="$HAMLET_DEFS" "$dir/replay_cli" stopped < "$dir/rs.in" \
        > "$dir/rs" 2> "$dir/rs.err"
    rc=$?
    ev_split "$dir/rs"
    if [ "$rc2" -eq 1 ] && [ "$(cat "$dir/rs2.err")" = "hamlet: bad frame at line 2: n;;e
hamlet: world stopped: view scene missing" ] &&
        grep -q '^error view scene missing$' "$dir/rs2" &&
        [ "$rc" -eq 1 ] &&
        [ "$(cat "$dir/rs.err")" = "hamlet: world stopped: view scene missing" ] &&
        grep -q '^error view scene missing$' "$dir/rs.dump" &&
        [ "$(rp_tick rs.dump)" = 1 ] && [ "$(rp_player rs.dump)" = 3 ] &&
        [ "$(awk 'END { print NR }' "$dir/rs.ev")" -eq 2 ] &&
        [ "$(awk -F'\t' 'NR == 2 { print $3 }' "$dir/rs.ev")" = create ]
    then
        pass replay-stopped
    else
        fail replay-stopped "rc=$rc, want the dump, the table and exit 1 with the reason alone"
        cat "$dir/rs.err"
        sed -n '1,6p' "$dir/rs"
    fi
else
    fail replay-stopped "harness did not compile"
fi

# Request 04: the frame dump, and the hash its index is made with.
# test/sha256.c is hamlet_sha256 alone: FIPS 180-4's examples, and one
# message taken in pieces of every size (kat); and the digest of a
# file, which is compared with sha256sum's at 0 to 1,000,000 bytes, at
# the lengths where the padding changes shape, read whole and in sevens.
# The harness is built with the compiler's undefined-behaviour checks
# where it has them, so that a rule of the standard broken with nothing
# to show for it (a NULL handed to memcpy with nothing to copy) fails
# the check as well; without them it is built plain.
shaok=0
if $hcc -fsanitize=undefined -fno-sanitize-recover=undefined -I. \
        -o "$dir/sha256" test/sha256.c hamlet_sha256.c 2> /dev/null ||
    $hcc -I. -o "$dir/sha256" test/sha256.c hamlet_sha256.c
then
    shaok=1
    if "$dir/sha256" kat > "$dir/sha.out" 2> "$dir/sha.err" && [ ! -s "$dir/sha.out" ]
    then
        pass sha256-kat
    else
        fail sha256-kat "harness exit $?"
        sed -n '1,4p' "$dir/sha.err"
    fi
else
    fail sha256-kat "harness did not compile"
fi
awk 'BEGIN { for (i = 0; i < 1000000; i++) printf "%c", 33 + (i * 7) % 94 }' > "$dir/sha.big"
for n in 0 3 55 56 63 64 65 119 120 1000000; do
    : > "$dir/sha.in"
    [ "$n" -gt 0 ] && dd if="$dir/sha.big" of="$dir/sha.in" bs="$n" count=1 2> /dev/null
    exp=$(sha256sum < "$dir/sha.in" | awk '{ print $1 }')
    [ "$(wc -c < "$dir/sha.in" | tr -d ' ')" = "$n" ] &&
        [ "$("$dir/sha256" file "$dir/sha.in" 4096 2> /dev/null)" = "$exp" ] &&
        [ "$("$dir/sha256" file "$dir/sha.in" 7 2> /dev/null)" = "$exp" ] || shaok=0
done
if [ "$shaok" -eq 1 ]; then
    pass sha256-known
else
    fail sha256-known "hamlet_sha256 and sha256sum disagree (last length $n)"
fi

# test/frame_dump.c holds what no command line can reach, one law per
# mode:
#   geometry  vigil's drift at known times; the contact sheet's size;
#             the dump's limits
#   api       hamlet_dump_run over views no flag can make, and what a
#             refused dump leaves behind
# and prints what the CLI's index is compared with below.
fd_modes="geometry api"
fd_ok=0
if $hcc -I. -o "$dir/frame_dump" test/frame_dump.c hamlet_world.c $roll_c hamlet_view.c $defs_c hamlet_dump.c hamlet_sha256.c -lm
then
    fd_ok=1
    mkdir -p "$dir/fdapi"
    for m in $fd_modes; do
        if HAMLET_DEFS="$HAMLET_DEFS" "$dir/frame_dump" "$m" "$dir/fdapi" \
            > "$dir/fd.out" 2> "$dir/fd.err" && [ ! -s "$dir/fd.out" ]
        then
            pass "dump-$m"
        else
            fail "dump-$m" "harness exit $?"
            sed -n '1,4p' "$dir/fd.err"
        fi
    done
    rm -rf "$dir/fdapi"
else
    for m in $fd_modes; do
        fail "dump-$m" "harness did not compile"
    done
fi

# The dump form of the command: frames of the display at a list of
# times, an index row for each, and a contact sheet.
#   fd_run NAME ARGS   run it; stdout to $dir/NAME.out, stderr to
#                      $dir/NAME.err, the exit code to $rc
#   fd_col FILE N      column N of an index, without its header
#   fd_refused MSG ARGS   0 if those flags exit 1 with exactly MSG and
#                         write nothing: no stdout, no directory, no
#                         sheet
#   fd_refused_out MSG ARGS   the same for a dump that was to write
#                             frames and a sheet: neither is made
FDHDR=$(printf 'n\tt_sec\tcycle\tseed\ttick\tstate_hash\tframe_sha256\tdrift\tdim\ttile')
fd_run() {
    fdn=$dir/$1
    shift
    "$BIN" "$@" < /dev/null > "$fdn.out" 2> "$fdn.err"
    rc=$?
}
fd_col() {
    awk -F'\t' -v c="$2" 'NR > 1 { print $c }' "$1"
}
fd_refused() {
    fdmsg=$1
    shift
    rm -rf "$dir/fdno" "$dir/fdno.sheet"
    "$BIN" "$@" < /dev/null > "$dir/fdr.out" 2> "$dir/fdr.err"
    [ $? -eq 1 ] && [ ! -s "$dir/fdr.out" ] && [ ! -e "$dir/fdno" ] &&
        [ ! -e "$dir/fdno.sheet" ] && [ "$(cat "$dir/fdr.err")" = "$fdmsg" ]
}
fd_refused_out() {
    fdmsg=$1
    shift
    fd_refused "$fdmsg" "$@" --frames-out "$dir/fdno" --sheet "$dir/fdno.sheet"
}
goldppm_sha=$(tr -d ' \t\r\n' < test/gold/seed1-time25.ppm.sha256)
absbin=$BIN
case $BIN in /*) ;; *) absbin=$(pwd)/$BIN ;; esac

# Criterion 2, and the two hashes of the index. Nine frames around
# t = 25 s: the row at 25.000 names the gold frame, and so does
# sha256sum of its file. Every row's frame_sha256 is sha256sum of its
# file; every state_hash is the sha256 of hamlet_world_dump for the
# world at that row's tick, which a harness prints; and no two of the
# nine states or the nine frames are the same.
fd_run fda --seed 1 --from 24 --to 26 --every 0.25 --frames-out "$dir/fda" --sheet "$dir/fda.sheet"
fdidx=$dir/fda/index.tsv
row25=$(awk -F'\t' '$2 == "25.000" { print $1, $3, $4, $5, $7, $8, $9 }' "$fdidx" 2> /dev/null)
gold_rc=$rc
# With neither --frames-out nor --sheet the index is all there is, on
# stdout: one row, and it names the gold frame too.
( cd "$dir" && mkdir -p fdq && cd fdq && "$absbin" --seed 1 --at 25 < /dev/null > ../fdq.out 2> ../fdq.err )
rc=$?
if [ "$gold_rc" -eq 0 ] && [ ! -s "$dir/fda.out" ] && [ ! -s "$dir/fda.err" ] &&
    [ "$row25" = "4 1 1 100 $goldppm_sha 0,0 1.000" ] &&
    [ "$(sha256sum < "$dir/fda/frame-00004.ppm" | awk '{ print $1 }')" = "$goldppm_sha" ] &&
    [ "$rc" -eq 0 ] && [ ! -s "$dir/fdq.err" ] && [ -z "$(ls "$dir/fdq")" ] &&
    [ "$(sed -n '1p' "$dir/fdq.out")" = "$FDHDR" ] &&
    [ "$(sed -n '2,$p' "$dir/fdq.out" | cut -f1-5,7-10)" = "$(printf '0\t25.000\t1\t1\t100\t%s\t0,0\t1.000\t-' "$goldppm_sha")" ]
then
    pass dump-gold
else
    fail dump-gold "rc=$gold_rc and $rc, the frame at t = 25.0 is not the gold frame: [$row25]"
    cat "$dir/fda.err" "$dir/fdq.err"
fi
hok=$fd_ok
[ "$(sed -n '1p' "$fdidx" 2> /dev/null)" = "$FDHDR" ] || hok=0
[ "$(awk 'END { print NR }' "$fdidx" 2> /dev/null)" = 10 ] || hok=0
[ "$(ls "$dir/fda" 2> /dev/null | wc -l | tr -d ' ')" = 10 ] || hok=0
i=0
while [ "$i" -lt 9 ]; do
    line=$((i + 2))
    tick=$(awk -F'\t' -v l="$line" 'NR == l { print $5 }' "$fdidx" 2> /dev/null)
    st=$(awk -F'\t' -v l="$line" 'NR == l { print $6 }' "$fdidx" 2> /dev/null)
    fr=$(awk -F'\t' -v l="$line" 'NR == l { print $7 }' "$fdidx" 2> /dev/null)
    [ "$tick" = $((96 + i)) ] &&
        [ "$(sha256sum < "$dir/fda/frame-0000$i.ppm" | awk '{ print $1 }')" = "$fr" ] &&
        [ "$("$dir/frame_dump" state 1 "$tick" 2> /dev/null | sha256sum | awk '{ print $1 }')" = "$st" ] || hok=0
    i=$((i + 1))
done
[ "$(fd_col "$fdidx" 6 | sort -u | wc -l | tr -d ' ')" = 9 ] || hok=0
[ "$(fd_col "$fdidx" 7 | sort -u | wc -l | tr -d ' ')" = 9 ] || hok=0
if [ "$hok" -eq 1 ]; then
    pass dump-hashes
else
    fail dump-hashes "a row's hash is not sha256sum of its frame or of its world's dump"
fi

# Criterion 3, first half: a dumped frame is the frame --time and --ppm
# write for the same time and seed, byte for byte. Five of the nine,
# and three more across the first cycle boundary, at 150 s.
fok=1
for pair in 0:24 2:24.5 4:25 6:25.500 8:26; do
    "$BIN" --seed 1 --time "${pair#*:}" --ppm "$dir/fd1.ppm" > /dev/null 2>&1
    cmp -s "$dir/fd1.ppm" "$dir/fda/frame-0000${pair%%:*}.ppm" || fok=0
done
fd_run fdb --seed 1 --at 149.75,150,150.25 --frames-out "$dir/fdb"
for pair in 0:149.75 1:150 2:150.25; do
    "$BIN" --seed 1 --time "${pair#*:}" --ppm "$dir/fd1.ppm" > /dev/null 2>&1
    [ -s "$dir/fd1.ppm" ] && cmp -s "$dir/fd1.ppm" "$dir/fdb/frame-0000${pair%%:*}.ppm" || fok=0
done
if [ "$fok" -eq 1 ] && [ "$rc" -eq 0 ]; then
    pass dump-frames
else
    fail dump-frames "a dumped frame is not the frame of --time and --ppm (rc=$rc)"
fi

# Criterion 3, second half, over a range that has a cycle boundary in
# it (0 to 30 s has none): 149 to 151 s is ticks 596 to 599 of cycle 1
# and ticks 0 to 4 of cycle 2, whose seed is the cycle seed. --to is
# inclusive. With no --frames-out the index is on stdout, and nothing
# but the sheet is written. An index on stdout is the index that is
# written beside the frames, hashes and all, but for its tiles.
c2=$("$dir/frame_dump" cycle-seed 1 2 2> /dev/null)
fd_run fdc --seed 1 --from 149 --to 151 --every 0.25 --sheet "$dir/fdc.sheet"
{
    printf 'n\tt_sec\tcycle\tseed\ttick\n'
    i=0
    for t in 149.000 149.250 149.500 149.750; do
        printf '%s\t%s\t1\t1\t%s\n' "$i" "$t" $((596 + i))
        i=$((i + 1))
    done
    for t in 150.000 150.250 150.500 150.750 151.000; do
        printf '%s\t%s\t2\t%s\t%s\n' "$i" "$t" "$c2" $((i - 4))
        i=$((i + 1))
    done
} > "$dir/fdc.want"
cut -f1-5 "$dir/fdc.out" > "$dir/fdc.got"
idx_rc=$rc
fd_run fdc2 --seed 1 --from 24 --to 26 --every 0.25
cut -f1-9 "$dir/fdc2.out" > "$dir/fdc2.got"
cut -f1-9 "$dir/fda/index.tsv" > "$dir/fdc2.want"
if [ "$idx_rc" -eq 0 ] && [ ! -s "$dir/fdc.err" ] && [ -n "$c2" ] && [ "$c2" != 1 ] &&
    [ "$rc" -eq 0 ] && [ -s "$dir/fdc2.got" ] && cmp -s "$dir/fdc2.got" "$dir/fdc2.want" &&
    [ "$(fd_col "$dir/fdc2.out" 10 | sort -u)" = "-" ] &&
    [ "$(sed -n '1p' "$dir/fdc.out")" = "$FDHDR" ] &&
    cmp -s "$dir/fdc.got" "$dir/fdc.want" &&
    [ "$(fd_col "$dir/fdc.out" 8 | sort -u)" = "0,0" ] &&
    [ "$(fd_col "$dir/fdc.out" 9 | sort -u)" = "1.000" ] &&
    [ "$(fd_col "$dir/fdc.out" 10 | tr '\n' ' ')" = "0 1 2 3 4 5 6 7 8 " ] &&
    awk -F'\t' 'NF != 10 { bad = 1 } END { exit bad }' "$dir/fdc.out"
then
    pass dump-index
else
    fail dump-index "rc=$idx_rc and $rc, the rows across the cycle boundary are not as worked out"
    cat "$dir/fdc.err"
    cut -f1-5 "$dir/fdc.out" | sed -n '1,11p'
fi

# Criterion 4: a second run gives the same index, frames and sheet.
fd_run fdd --seed 1 --from 24 --to 26 --every 0.25 --frames-out "$dir/fdd" --sheet "$dir/fdd.sheet"
dok=1
cmp -s "$dir/fda/index.tsv" "$dir/fdd/index.tsv" || dok=0
cmp -s "$dir/fda.sheet" "$dir/fdd.sheet" || dok=0
for i in 0 1 2 3 4 5 6 7 8; do
    cmp -s "$dir/fda/frame-0000$i.ppm" "$dir/fdd/frame-0000$i.ppm" || dok=0
done
if [ "$dok" -eq 1 ] && [ "$rc" -eq 0 ] && [ -s "$dir/fdd.sheet" ]; then
    pass dump-determinism
else
    fail dump-determinism "two runs of the same dump differ"
fi
rm -rf "$dir/fdd" "$dir/fdd.sheet"

# Criterion 5: with no --seed the base seed is read from hamlet.seed at
# each cycle start, as on the display path: 7, and then cycle 2's seed
# for a base of 7. With --seed the file is not read.
mkdir -p "$dir/fdseed"
echo 7 > "$dir/fdseed/hamlet.seed"
c72=$("$dir/frame_dump" cycle-seed 7 2 2> /dev/null)
( cd "$dir/fdseed" && "$absbin" --from 149 --to 151 --every 0.25 --sheet s.ppm \
    < /dev/null > idx 2> err )
rc=$?
( cd "$dir/fdseed" && "$absbin" --seed 1 --at 149.75,150 --sheet s1.ppm \
    < /dev/null > idx1 2> /dev/null )
if [ "$rc" -eq 0 ] && [ -n "$c72" ] && [ "$c72" != "$c2" ] &&
    [ "$(fd_col "$dir/fdseed/idx1" 4 | tr '\n' ' ')" = "1 $c2 " ] &&
    [ "$(fd_col "$dir/fdseed/idx" 4 | tr '\n' ' ')" = "7 7 7 7 $c72 $c72 $c72 $c72 $c72 " ] &&
    [ "$(fd_col "$dir/fdseed/idx" 3 | tr '\n' ' ')" = "1 1 1 1 2 2 2 2 2 " ]
then
    pass dump-seed-file
else
    fail dump-seed-file "rc=$rc, hamlet.seed was not read at the cycle starts"
    cat "$dir/fdseed/err"
fi

# Times are decimals with at most three places, kept as whole
# milliseconds, so the grid never drifts: 0 to 2 s every 0.1 s is 21
# frames, and each is the tick --time draws for the time its row
# prints. A step that does not divide the range stops short of --to:
# 0 to 1 every 0.3 ends at 0.9. Anything else is refused by name and
# nothing is written: a sign, an exponent, hex, nan, inf, a blank, a
# bare or missing point, a fourth decimal, a time past 2,500,000 s or
# too long for any number, a step of nothing, and a range that runs
# backwards. 2,500,000 itself is taken as a time and as a step: the
# refusals below come after it has been read, and draw nothing.
fd_run fdt --seed 1 --from 0 --to 2 --every 0.1 --sheet "$dir/fdt.sheet"
tok=1
[ "$rc" -eq 0 ] && [ "$(awk 'END { print NR }' "$dir/fdt.out")" = 22 ] || tok=0
[ "$(fd_col "$dir/fdt.out" 2 | tr '\n' ' ')" = "0.000 0.100 0.200 0.300 0.400 0.500 0.600 0.700 0.800 0.900 1.000 1.100 1.200 1.300 1.400 1.500 1.600 1.700 1.800 1.900 2.000 " ] || tok=0
[ "$(fd_col "$dir/fdt.out" 5 | tr '\n' ' ')" = "0 0 0 1 1 2 2 2 3 3 4 4 4 5 5 6 6 6 7 7 8 " ] || tok=0
for t in $(fd_col "$dir/fdt.out" 2); do
    [ "$("$BIN" --seed 1 --time "$t" 2> /dev/null | awk '$1 == "tick" { print $2 }')" = \
        "$(awk -F'\t' -v t="$t" '$2 == t { print $5 }' "$dir/fdt.out")" ] || tok=0
done
fd_run fdt2 --seed 1 --from 0 --to 1 --every 0.3
[ "$rc" -eq 0 ] && [ "$(fd_col "$dir/fdt2.out" 2 | tr '\n' ' ')" = "0.000 0.300 0.600 0.900 " ] || tok=0
fd_run fdt2 --seed 1 --from 0 --to 0 --every 2500000
[ "$rc" -eq 0 ] && [ "$(fd_col "$dir/fdt2.out" 2)" = "0.000" ] || tok=0
fd_refused_out "hamlet: --from 2500000 is after --to 0" --seed 1 --from 2500000 --to 0 --every 1 || tok=0
fd_refused_out "hamlet: 2500001 frames is over the limit of 5 (--max-frames)" \
    --seed 1 --from 0 --to 2500000 --every 1 --max-frames 5 || tok=0
fd_refused_out "hamlet: 2 frames is over the limit of 1 (--max-frames)" \
    --seed 1 --at 0,2500000 --max-frames 1 || tok=0
for bad in nan inf -1 +1 1e3 0x10 ' 1' '1 ' 1. .5 1.2345 2500000.001 3000000 \
    99999999999999999999999 ''; do
    fd_refused_out "hamlet: bad time: $bad" --seed 1 --from 0 --to "$bad" --every 1 || tok=0
    fd_refused_out "hamlet: bad time: $bad" --seed 1 --from "$bad" --to 9 --every 1 || tok=0
done
for bad in 0 0.000 0.0001 nan -1 ''; do
    fd_refused_out "hamlet: bad step: $bad" --seed 1 --from 0 --to 1 --every "$bad" || tok=0
done
fd_refused_out "hamlet: --from 2 is after --to 1.999" --seed 1 --from 2 --to 1.999 --every 1 || tok=0
if [ "$tok" -eq 1 ]; then
    pass dump-times
else
    fail dump-times "the time grid or a refusal at the time border is wrong"
    cat "$dir/fdr.err"
fi

# --at names the times one by one: what requests 07 and 09 to 11 need
# and a range cannot give. The frames are those of --time. The times
# must ascend, strictly; --at and a range do not go together. A time
# may be written at any length.
fd_run fde --seed 1 --at 0,25,60,150 --frames-out "$dir/fde"
aok=1
[ "$rc" -eq 0 ] &&
    [ "$(fd_col "$dir/fde/index.tsv" 2 | tr '\n' ' ')" = "0.000 25.000 60.000 150.000 " ] &&
    [ "$(fd_col "$dir/fde/index.tsv" 5 | tr '\n' ' ')" = "0 100 240 0 " ] &&
    [ "$(fd_col "$dir/fde/index.tsv" 3 | tr '\n' ' ')" = "1 1 1 2 " ] || aok=0
for pair in 0:0 1:25 2:60 3:150; do
    "$BIN" --seed 1 --time "${pair#*:}" --ppm "$dir/fd1.ppm" > /dev/null 2>&1
    cmp -s "$dir/fd1.ppm" "$dir/fde/frame-0000${pair%%:*}.ppm" || aok=0
done
rm -rf "$dir/fde"
fd_run fde --seed 1 --at 0000000000000000000000000000000000.5,1
[ "$rc" -eq 0 ] && [ "$(fd_col "$dir/fde.out" 2 | tr '\n' ' ')" = "0.500 1.000 " ] || aok=0
for bad in 25,25 25,10 '' , 1, ,1 1,,2 1,x 1,2.0005 '1, 2' 0,2500000.001; do
    fd_refused_out "hamlet: bad time list: $bad" --seed 1 --at "$bad" || aok=0
done
fd_refused_out "hamlet: use --at, or --from, --to and --every, not both" \
    --seed 1 --at 1 --from 0 || aok=0
fd_refused_out "hamlet: use --at, or --from, --to and --every, not both" \
    --seed 1 --every 1 --at 1 || aok=0
fd_refused_out "hamlet: use --at, or --from, --to and --every, not both" \
    --seed 1 --at 1 --to 5 || aok=0
# What is echoed from the command line is escaped (CONTRACT 14): a
# list with a line end in it cannot forge a second line of complaint.
fd_refused_out 'hamlet: bad time list: 1\012hamlet: forged' \
    --seed 1 --at "$(printf '1\nhamlet: forged')" || aok=0
if [ "$aok" -eq 1 ]; then
    pass dump-at
else
    fail dump-at "rc=$rc, --at did not dump the named times, or took a bad list"
    cat "$dir/fdr.err"
fi

# Drift. Vigil moves every scene on an 8 px circle; at t seconds its
# offset is 8 cos(t / 480), 8 sin(t / 480), each rounded to the nearest
# pixel: 8,0 at 25 s and 7,4 at 240 s. --drift vigil works the offset
# out from the time, and gives the file that --drift X,Y gives with
# those numbers, at both times. The index names the pixels. No
# drift, a drift of 0,0 and a dim of 1 are the same dump. A drift is
# two whole numbers of pixels, each 64 at most either way, or the word
# vigil, whose offset turns with the milliseconds: 8,0 at 30 s and 8,1
# a quarter second on. (That a drifted frame is the view's own frame
# with that drift is in dump-api.)
# A drift moves the whole picture that many pixels, right and down for
# numbers above 0, over the frame's background: each pixel of a
# drifted frame is the plain frame's pixel that far back, or
# background where that is off the frame. shift.py holds 8,0, 7,4 and
# -64,64 to that, pixel for pixel.
# Until request 06 the frame at 25 s moved by 8,0 was also held to
# 38ee7b5a..., Audit's record of vigil's own dump of that scene.
# Request 06 rolled another village, and nothing here ties a frame to
# vigil's real output again until vigil's dump of it is recorded.
cat > "$dir/shift.py" <<'PY'
import sys

def ppm(path):
    data = open(path, "rb").read()
    magic, size, top, pixels = data.split(b"\n", 3)
    w, h = (int(v) for v in size.split())
    if magic != b"P6" or top != b"255" or len(pixels) != w * h * 3:
        sys.exit("%s is not a frame" % path)
    return w, h, pixels

dx, dy = int(sys.argv[3]), int(sys.argv[4])
w, h, plain = ppm(sys.argv[1])
w2, h2, moved = ppm(sys.argv[2])
bg = plain[:3]
if (w, h) != (w2, h2) or plain == moved:
    sys.exit(1)
for y in range(h):
    if 0 <= y - dy < h:
        row = plain[(y - dy) * w * 3:(y - dy + 1) * w * 3]
        want = bg * dx + row[:(w - dx) * 3] if dx >= 0 else row[-dx * 3:] + bg * -dx
    else:
        want = bg * w
    if moved[y * w * 3:(y + 1) * w * 3] != want:
        sys.exit(1)
PY
fd_run fdp --seed 1 --at 25,240 --frames-out "$dir/fdp"
fd_run fdf --seed 1 --at 25 --drift 8,0 --frames-out "$dir/fdf"
fd_run fdf2 --seed 1 --at 240 --drift 7,4 --frames-out "$dir/fdf2"
fd_run fdf3 --seed 1 --at 25 --drift -64,64 --frames-out "$dir/fdf3"
fd_run fdg --seed 1 --at 25,240 --drift vigil --frames-out "$dir/fdg"
fd_run fdh --seed 1 --at 25 --drift 0,0 --dim 1 --frames-out "$dir/fdh"
fd_run fdi --seed 1 --at 25 --drift -64,64 --dim 1.000 --sheet "$dir/fdi.sheet"
rok=1
fdf_sha=$(sha256sum < "$dir/fdf/frame-00000.ppm" | awk '{ print $1 }')
[ -n "$fdf_sha" ] && [ "$fdf_sha" != "$goldppm_sha" ] &&
    [ "$(fd_col "$dir/fdf/index.tsv" 7)" = "$fdf_sha" ] &&
    [ "$(fd_col "$dir/fdf/index.tsv" 8)" = "8,0" ] &&
    cmp -s "$dir/fdf/frame-00000.ppm" "$dir/fdg/frame-00000.ppm" &&
    [ "$(fd_col "$dir/fdf2/index.tsv" 8)" = "7,4" ] &&
    cmp -s "$dir/fdf2/frame-00000.ppm" "$dir/fdg/frame-00001.ppm" &&
    python3 "$dir/shift.py" "$dir/fdp/frame-00000.ppm" "$dir/fdf/frame-00000.ppm" 8 0 &&
    python3 "$dir/shift.py" "$dir/fdp/frame-00001.ppm" "$dir/fdf2/frame-00000.ppm" 7 4 &&
    python3 "$dir/shift.py" "$dir/fdp/frame-00000.ppm" "$dir/fdf3/frame-00000.ppm" -64 64 &&
    [ "$(fd_col "$dir/fdg/index.tsv" 8 | tr '\n' ' ')" = "8,0 7,4 " ] &&
    cmp -s "$dir/fdh/frame-00000.ppm" "$dir/fda/frame-00004.ppm" &&
    [ "$(sed -n '2p' "$dir/fdh/index.tsv" | cut -f2-9)" = "$(sed -n '6p' "$dir/fda/index.tsv" | cut -f2-9)" ] &&
    [ "$(fd_col "$dir/fdi.out" 8)" = "-64,64" ] &&
    [ "$(fd_col "$dir/fdi.out" 7)" != "$goldppm_sha" ] || rok=0
rm -rf "$dir/fdf" "$dir/fdf2" "$dir/fdf3" "$dir/fdg" "$dir/fdh" "$dir/fdp"
fd_run fdi2 --seed 1 --at 1 --drift 0,-5
[ "$rc" -eq 0 ] && [ "$(fd_col "$dir/fdi2.out" 8)" = "0,-5" ] || rok=0
fd_run fdi2 --seed 1 --at 1 --drift 64,-64
[ "$rc" -eq 0 ] && [ "$(fd_col "$dir/fdi2.out" 8)" = "64,-64" ] || rok=0
fd_run fdi2 --seed 1 --at 30,30.25 --drift vigil
[ "$rc" -eq 0 ] && [ "$(fd_col "$dir/fdi2.out" 8 | tr '\n' ' ')" = "8,0 8,1 " ] || rok=0
for bad in 65,0 0,65 -65,0 0,-65 1 1, ,1 1,2,3 a,b 1.5,0 ' 1,2' 1,+2 vigil2 Vigil ''; do
    fd_refused_out "hamlet: bad drift: $bad" --seed 1 --at 25 --drift "$bad" || rok=0
done
if [ "$rok" -eq 1 ]; then
    pass dump-drift
else
    fail dump-drift "a drifted frame, its index row or a refusal is wrong"
    cat "$dir/fdr.err"
fi

# Dim, a preview of the monitor at night: each channel of each pixel
# is multiplied by the factor and rounded to nearest, halves up, so
# bg_alt EEEEEF becomes 646464 at 0.42, in the frames and in the
# sheet's gutters. The tiles are made from the dimmed frame, and the
# row's hash is the dimmed frame's. The index says so. Other factors
# pin the rounding: 0.25 puts EE on a half (3C), 0.3 parts EE from EF
# (47 and 48), 0.95 is nearly none, and 0.001, the least, is black. A
# factor is a decimal over 0 and at most 1.
fd_run fdj --seed 1 --at 25 --dim 0.42 --frames-out "$dir/fdj" --sheet "$dir/fdj.sheet"
mok=1
[ "$rc" -eq 0 ] && [ "$(fd_col "$dir/fdj/index.tsv" 9)" = "0.420" ] &&
    [ "$(fd_col "$dir/fdj/index.tsv" 7)" = "$(sha256sum < "$dir/fdj/frame-00000.ppm" | awk '{ print $1 }')" ] || mok=0
fd_run fdj3 --seed 1 --at 25 --dim 0.95 --frames-out "$dir/fdj3"
[ "$rc" -eq 0 ] || mok=0
python3 - "$dir/fda/frame-00004.ppm" "$dir/fdj/frame-00000.ppm" "$dir/fdj3/frame-00000.ppm" "$dir/fdj.sheet" <<'PY' || mok=0
import sys
head = b'P6\n1920 1080\n255\n'
plain = open(sys.argv[1], 'rb').read()
if not plain.startswith(head):
    sys.exit('header')
for path, milli in ((sys.argv[2], 420), (sys.argv[3], 950)):
    dimmed = open(path, 'rb').read()
    table = bytes((c * milli + 500) // 1000 for c in range(256))
    if not dimmed.startswith(head) or dimmed[len(head):] != plain[len(head):].translate(table):
        sys.exit('a channel is not its 0.%03d, rounded' % milli)
dimmed = open(sys.argv[2], 'rb').read()[len(head):]
if bytes((0x64, 0x64, 0x64)) not in dimmed:
    sys.exit('bg_alt is not 646464 at 0.42')
sheet = open(sys.argv[4], 'rb').read()
shead = b'P6\n1960 286\n255\n'
if not sheet.startswith(shead):
    sys.exit('the dimmed sheet is not 1960x286')
px = sheet[len(shead):]
if px[:1960 * 8 * 3] != bytes((0x64, 0x64, 0x64)) * (1960 * 8):
    sys.exit('the dimmed sheet has a margin that is not 646464')
for i in range(4000):
    x, y = (i * 7919) % 480, (i * 104729) % 270
    for ch in range(3):
        t = 0
        for j in range(4):
            o = ((4 * y + j) * 1920 + 4 * x) * 3 + ch
            t += dimmed[o] + dimmed[o + 3] + dimmed[o + 6] + dimmed[o + 9]
        if px[((8 + y) * 1960 + 8 + x) * 3 + ch] != (t + 8) >> 4:
            sys.exit('a dimmed tile is not made from the dimmed frame')
PY
rm -rf "$dir/fdj" "$dir/fdj3"
for pair in 0.25:3c3c3c 0.3:474748 0.001:000000 1:eeeeef; do
    fd_run fdj2 --seed 1 --at 25 --dim "${pair%%:*}" --sheet "$dir/fdj2.sheet"
    [ "$rc" -eq 0 ] && [ "$(od -An -tx1 -j16 -N3 "$dir/fdj2.sheet" | tr -d ' \n')" = "${pair#*:}" ] || mok=0
done
[ "$(fd_col "$dir/fdj2.out" 9)" = "1.000" ] || mok=0
fd_run fdj2 --seed 1 --at 25 --dim 0.001
[ "$rc" -eq 0 ] && [ "$(fd_col "$dir/fdj2.out" 9)" = "0.001" ] || mok=0
for bad in 0 0.000 1.001 2 x -0.5 .5 0.4205 ''; do
    fd_refused_out "hamlet: bad dim: $bad" --seed 1 --at 25 --dim "$bad" || mok=0
done
if [ "$mok" -eq 1 ]; then
    pass dump-dim
else
    fail dump-dim "a dimmed frame, its index row or a refusal is wrong"
    cat "$dir/fdr.err"
fi

# Criterion 6, the contact sheet: a PPM 1960 wide with an 8 px margin
# and 8 px gutters of bg_alt, and each tile a quarter-size copy of its
# frame, every pixel the rounded mean of a 4x4 block. Nine frames are
# three rows: 842 high, with three cells left empty. With more than 16
# frames only every Kth gets a tile, from the first, and the index says
# which: 31 frames is every second, 16 tiles, four full rows, 1120
# high. Both sheets are checked whole for their margins, gutters and
# empty cells, and every tile against a box filter worked here,
# independently, on a spread of its pixels; the second against the
# frames its index names, the ten-thousandth name's digits included
# (frame-00030).
cat > "$dir/sheetcheck.py" <<'PY'
import sys
sheet, frames, n, every = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
tiles = (n + every - 1) // every
rows = (tiles + 3) // 4
W, H, TW, TH, G = 1960, 8 + 278 * rows, 480, 270, 8
data = open(sheet, 'rb').read()
head = b'P6\n%d %d\n255\n' % (W, H)
if not data.startswith(head):
    sys.exit('the sheet is not %dx%d' % (W, H))
px = data[len(head):]
if len(px) != W * H * 3:
    sys.exit('the sheet is not its size')
alt = bytes((0xEE, 0xEE, 0xEF))
def row(y, x0, x1):
    return px[(y * W + x0) * 3:(y * W + x1) * 3]
for y in range(H):
    if y < G or (y - G) % (TH + G) >= TH:
        if row(y, 0, W) != alt * W:
            sys.exit('a gutter row is not bg_alt at y=%d' % y)
        continue
    for c in range(5):
        x0 = c * (TW + G)
        if row(y, x0, x0 + G) != alt * G:
            sys.exit('a gutter column is not bg_alt at %d,%d' % (x0, y))
    r = (y - G) // (TH + G)
    for c in range(4):
        if r * 4 + c >= tiles:
            x0 = G + c * (TW + G)
            if row(y, x0, x0 + TW) != alt * TW:
                sys.exit('an empty cell is not bg_alt at %d,%d' % (x0, y))
fh = b'P6\n1920 1080\n255\n'
for t in range(tiles):
    f = open('%s/frame-%05d.ppm' % (frames, t * every), 'rb').read()[len(fh):]
    ox, oy = G + (t % 4) * (TW + G), G + (t // 4) * (TH + G)
    pts = [(0, 0), (TW - 1, 0), (0, TH - 1), (TW - 1, TH - 1)]
    pts += [((i * 7919) % TW, (i * 104729) % TH) for i in range(3000)]
    for x, y in pts:
        for ch in range(3):
            s = 0
            for j in range(4):
                o = ((4 * y + j) * 1920 + 4 * x) * 3 + ch
                s += f[o] + f[o + 3] + f[o + 6] + f[o + 9]
            if px[((oy + y) * W + ox + x) * 3 + ch] != (s + 8) >> 4:
                sys.exit('tile %d pixel %d,%d is not the mean of its block' % (t, x, y))
PY
sok=0
python3 "$dir/sheetcheck.py" "$dir/fda.sheet" "$dir/fda" 9 1 || sok=1
fd_run fdk --seed 1 --from 10 --to 17.5 --every 0.25 --frames-out "$dir/fdk" --sheet "$dir/fdk.sheet"
tilewant=
i=0
while [ "$i" -lt 31 ]; do
    if [ $((i % 2)) -eq 0 ]; then tilewant="$tilewant$((i / 2)) "; else tilewant="$tilewant- "; fi
    i=$((i + 1))
done
[ "$rc" -eq 0 ] && [ "$(fd_col "$dir/fdk/index.tsv" 10 | tr '\n' ' ')" = "$tilewant" ] &&
    [ "$(ls "$dir/fdk" | wc -l | tr -d ' ')" = 32 ] && [ -s "$dir/fdk/frame-00030.ppm" ] &&
    [ "$(fd_col "$dir/fda/index.tsv" 10 | tr '\n' ' ')" = "0 1 2 3 4 5 6 7 8 " ] &&
    python3 "$dir/sheetcheck.py" "$dir/fdk.sheet" "$dir/fdk" 31 2 || sok=1
rm -rf "$dir/fdk"
if [ "$sok" -eq 0 ]; then
    pass dump-sheet
else
    fail dump-sheet "the contact sheet's size, gutters, tiles or tile column is wrong"
fi

# The forms of the command do not mix: the dump's flags are refused by
# name beside a batch, display or stats flag, and nothing is written.
# A dump needs its times. A flag with no value is named. And the dump
# reads no stdin: a script there changes nothing.
fdmix="hamlet: the frame dump (--from, --to, --every, --at, --frames-out, --sheet, --drift, --dim, --max-frames) cannot be combined with --ticks, --replay, --events, --time, --ppm or --cycle-stats"
xok=1
for other in '--ticks 5' --replay --events '--time 1' "--ppm $dir/fdno.ppm" --cycle-stats; do
    fd_refused "$fdmix" --seed 1 --at 1 --frames-out "$dir/fdno" $other || xok=0
    fd_refused "$fdmix" $other --sheet "$dir/fdno" || xok=0
done
for one in '--from 1' '--to 1' '--every 1' '--at 1' "--frames-out $dir/fdno" \
    "--sheet $dir/fdno.sheet" '--drift 1,1' '--dim 0.5' '--max-frames 5'; do
    fd_refused "$fdmix" --seed 1 --time 1 $one || xok=0
done
[ ! -e "$dir/fdno.ppm" ] || xok=0
fd_refused_out "hamlet: the frame dump needs --from, --to and --every, or --at" \
    --seed 1 --from 1 --to 2 || xok=0
fd_refused_out "hamlet: the frame dump needs --from, --to and --every, or --at" \
    --seed 1 --to 2 --every 1 || xok=0
fd_refused_out "hamlet: the frame dump needs --from, --to and --every, or --at" \
    --seed 1 --from 1 --every 1 || xok=0
fd_refused_out "hamlet: the frame dump needs --from, --to and --every, or --at" \
    --seed 1 || xok=0
for flag in --from --to --every --at --frames-out --sheet --drift --dim --max-frames; do
    fd_refused "hamlet: missing value for $flag" --seed 1 $flag || xok=0
done
printf 'create\nlook\nbogus\n' > "$dir/fdl.in"
"$BIN" --seed 1 --from 149 --to 151 --every 0.25 --sheet "$dir/fdl.sheet" \
    < "$dir/fdl.in" > "$dir/fdl.out" 2> "$dir/fdl.err"
[ $? -eq 0 ] && [ ! -s "$dir/fdl.err" ] && cmp -s "$dir/fdl.out" "$dir/fdc.out" &&
    cmp -s "$dir/fdl.sheet" "$dir/fdc.sheet" || xok=0
# Not one byte of it is read: what follows the dump on the same stdin
# still finds the whole script there.
( "$BIN" --seed 1 --at 1 > /dev/null 2>&1; cat ) < "$dir/fdl.in" > "$dir/fdl.left"
cmp -s "$dir/fdl.left" "$dir/fdl.in" || xok=0
if [ "$xok" -eq 1 ]; then
    pass dump-flags
else
    fail dump-flags "a mix of forms was taken, or a refusal is not by name"
    cat "$dir/fdr.err"
fi

# A dump makes its directory and its files, and replaces none of them:
# a directory that already holds an index.tsv is refused and left as
# it was, and so is the sheet that was there. The sheet may go into
# the new directory. A name that is a file, a directory that cannot be
# made and a sheet that cannot be written are refused before anything
# is written, and the directory made for the dump is taken back. A
# frame that is already there stops the dump, by name, and is left
# alone. A misuse prints the usage lines, and only those, after its
# complaint.
fd_run fdm --seed 1 --at 1 --frames-out "$dir/fdm/" --sheet "$dir/fdm/sheet.ppm"
iok=1
[ "$rc" -eq 0 ] && [ -s "$dir/fdm/index.tsv" ] && [ -s "$dir/fdm/frame-00000.ppm" ] &&
    [ "$(sed -n '2p' "$dir/fdm/sheet.ppm")" = "1960 286" ] &&
    [ "$(ls "$dir/fdm" | wc -l | tr -d ' ')" = 3 ] || iok=0
cp "$dir/fdm/index.tsv" "$dir/fdm.keep"
echo keep > "$dir/fdold.sheet"
"$BIN" --seed 1 --at 2,3 --frames-out "$dir/fdm" --sheet "$dir/fdold.sheet" \
    < /dev/null > "$dir/fdr.out" 2> "$dir/fdr.err"
[ $? -eq 1 ] && [ ! -s "$dir/fdr.out" ] &&
    [ "$(cat "$dir/fdr.err")" = "hamlet: already holds a dump: $dir/fdm" ] &&
    [ "$(cat "$dir/fdold.sheet")" = keep ] &&
    cmp -s "$dir/fdm/index.tsv" "$dir/fdm.keep" && [ ! -e "$dir/fdm/frame-00001.ppm" ] || iok=0
: > "$dir/fdfile"
"$BIN" --seed 1 --at 1 --frames-out "$dir/fdfile" < /dev/null > "$dir/fdr.out" 2> "$dir/fdr.err"
[ $? -eq 1 ] && [ ! -s "$dir/fdr.out" ] && [ ! -s "$dir/fdfile" ] &&
    [ "$(cat "$dir/fdr.err")" = "hamlet: not a directory: $dir/fdfile" ] || iok=0
"$BIN" --seed 1 --at 1 --frames-out "$dir/fdfile/sub/deep" < /dev/null > "$dir/fdr.out" 2> "$dir/fdr.err"
[ $? -eq 1 ] && [ ! -s "$dir/fdr.out" ] &&
    [ "$(cat "$dir/fdr.err")" = "hamlet: cannot make directory: $dir/fdfile/sub/deep" ] || iok=0
"$BIN" --seed 1 --at 1 --sheet "$dir/fdfile/s.ppm" < /dev/null > "$dir/fdr.out" 2> "$dir/fdr.err"
[ $? -eq 1 ] && [ ! -s "$dir/fdr.out" ] &&
    [ "$(cat "$dir/fdr.err")" = "hamlet: cannot write sheet: $dir/fdfile/s.ppm" ] || iok=0
fd_refused "hamlet: cannot write sheet: $dir/fdfile/s.ppm" \
    --seed 1 --at 1 --frames-out "$dir/fdno" --sheet "$dir/fdfile/s.ppm" || iok=0
fd_refused "hamlet: the sheet is the index: $dir/fdno/index.tsv" \
    --seed 1 --at 1 --frames-out "$dir/fdno" --sheet "$dir/fdno/index.tsv" || iok=0
fd_refused "hamlet: cannot write sheet: $dir/fd\\012no/s.ppm" \
    --seed 1 --at 1 --sheet "$dir/fd$(printf '\nno')/s.ppm" || iok=0
mkdir -p "$dir/fdstale"
echo keep > "$dir/fdstale/frame-00001.ppm"
"$BIN" --seed 1 --at 1,2,3 --frames-out "$dir/fdstale" < /dev/null > "$dir/fdr.out" 2> "$dir/fdr.err"
[ $? -eq 1 ] && [ ! -s "$dir/fdr.out" ] &&
    [ "$(cat "$dir/fdr.err")" = "hamlet: already there: $dir/fdstale/frame-00001.ppm" ] &&
    [ "$(cat "$dir/fdstale/frame-00001.ppm")" = keep ] &&
    [ -s "$dir/fdstale/frame-00000.ppm" ] && [ ! -e "$dir/fdstale/frame-00002.ppm" ] || iok=0
# The directory and the files in it are made as other tools make
# theirs: open to all, less the umask.
( umask 022; "$BIN" --seed 1 --at 1 --frames-out "$dir/fdperm" < /dev/null > /dev/null 2>&1 )
[ "$(ls -ld "$dir/fdperm" | cut -c1-10)" = drwxr-xr-x ] &&
    [ "$(ls -l "$dir/fdperm/index.tsv" | cut -c1-10)" = -rw-r--r-- ] &&
    [ "$(ls -l "$dir/fdperm/frame-00000.ppm" | cut -c1-10)" = -rw-r--r-- ] || iok=0
rm -rf "$dir/fdm" "$dir/fdstale" "$dir/fdperm"
"$BIN" --foo > "$dir/fdu.out" 2> "$dir/fdu.err"
[ $? -eq 1 ] && [ ! -s "$dir/fdu.out" ] &&
    [ "$(cat "$dir/fdu.err")" = "hamlet: unknown flag: --foo
$USAGE" ] || iok=0
if [ "$iok" -eq 1 ]; then
    pass dump-dir
else
    fail dump-dir "a directory was not made, was written to twice, or a refusal is wrong"
    cat "$dir/fdr.err"
fi

# No more than 2,400 frames (four full cycles, about 15 GB) unless
# --max-frames says so; it takes 1 to 99,999, the width of a frame's
# number. The count is checked before anything is opened or drawn.
kok=1
fd_refused "hamlet: 2401 frames is over the limit of 2400 (--max-frames)" \
    --seed 1 --from 0 --to 600 --every 0.25 --sheet "$dir/fdno" || kok=0
fd_refused_out "hamlet: 10 frames is over the limit of 9 (--max-frames)" \
    --seed 1 --from 0 --to 9 --every 1 --max-frames 9 || kok=0
fd_refused_out "hamlet: 3 frames is over the limit of 2 (--max-frames)" \
    --seed 1 --at 1,2,3 --max-frames 2 || kok=0
fd_refused_out "hamlet: out of range: 100000" --seed 1 --at 1 --max-frames 100000 || kok=0
fd_refused_out "hamlet: out of range: 0" --seed 1 --at 1 --max-frames 0 || kok=0
fd_run fdn --seed 1 --from 0 --to 8 --every 1 --max-frames 9 --sheet "$dir/fdn.sheet"
[ "$rc" -eq 0 ] && [ "$(awk 'END { print NR }' "$dir/fdn.out")" = 10 ] || kok=0
fd_run fdn --seed 1 --at 1 --max-frames 99999 --sheet "$dir/fdn.sheet"
[ "$rc" -eq 0 ] && [ "$(awk 'END { print NR }' "$dir/fdn.out")" = 2 ] || kok=0
if [ "$kok" -eq 1 ]; then
    pass dump-max-frames
else
    fail dump-max-frames "the limit on frames is not held, or not by name"
    cat "$dir/fdr.err"
fi

# The forms do not mix, whichever two flags it is: a batch flag
# (--ticks, --replay, --events), a display flag (--time, --ppm) and
# --cycle-stats are each refused beside one of another form, in either
# order, with one line on stderr, nothing on stdout and no frame
# written. Until this request --ticks beside --ppm alone was taken,
# and --ticks ignored.
fmok=1
fm_refused() {
    "$BIN" --seed 1 "$@" < /dev/null > "$dir/fdx.out" 2> "$dir/fdx.err"
    [ $? -eq 1 ] && [ ! -s "$dir/fdx.out" ] && [ ! -e "$dir/fdno.ppm" ] &&
        [ "$(awk 'END { print NR }' "$dir/fdx.err")" = 1 ]
}
for a in '--ticks 5' --replay --events; do
    for b in '--time 1' "--ppm $dir/fdno.ppm" --cycle-stats; do
        fm_refused $a $b || fmok=0
        fm_refused $b $a || fmok=0
    done
done
for b in '--time 1' "--ppm $dir/fdno.ppm"; do
    fm_refused $b --cycle-stats || fmok=0
    fm_refused --cycle-stats $b || fmok=0
done
fm_refused --ticks 5 --ppm "$dir/fdno.ppm" &&
    [ "$(cat "$dir/fdx.err")" = "hamlet: --ppm cannot be combined with --ticks" ] || fmok=0
if [ "$fmok" -eq 1 ]; then
    pass forms-do-not-mix
else
    fail forms-do-not-mix "two flags of different forms were taken together"
    cat "$dir/fdx.err"
fi

# A disk that fills: a frame, the sheet or the index cannot be written
# whole, and the dump stops there, by name. A frame that was cut short
# is not left behind. The index, which is written row by row, stops at
# the row that did not fit. A limit on the size of a file stands in for
# the full disk (the signal it raises is ignored, so the write fails as
# it would there): 1,000 blocks is less than a frame or a sheet, and one
# block is less than an index of a hundred rows.
( trap '' XFSZ; ulimit -f 1; dd if=/dev/zero of="$dir/fdlimit" bs=1024 count=8 ) > /dev/null 2>&1
wok=1
[ "$(wc -c < "$dir/fdlimit" | tr -d ' ')" -lt 8192 ] || wok=0
( trap '' XFSZ; ulimit -f 1000
  "$BIN" --seed 1 --at 1,2 --frames-out "$dir/fdfull" < /dev/null > "$dir/fdf1.out" 2> "$dir/fdf1.err" )
[ $? -eq 1 ] && [ ! -s "$dir/fdf1.out" ] &&
    [ "$(cat "$dir/fdf1.err")" = "hamlet: cannot write frame: $dir/fdfull/frame-00000.ppm" ] &&
    [ "$(ls "$dir/fdfull")" = index.tsv ] &&
    [ "$(cat "$dir/fdfull/index.tsv")" = "$FDHDR" ] || wok=0
( trap '' XFSZ; ulimit -f 1000
  "$BIN" --seed 1 --at 1 --sheet "$dir/fdfull.sheet" < /dev/null > "$dir/fdf2.out" 2> "$dir/fdf2.err" )
[ $? -eq 1 ] && [ "$(cat "$dir/fdf2.err")" = "hamlet: cannot write sheet: $dir/fdfull.sheet" ] &&
    [ "$(awk 'END { print NR }' "$dir/fdf2.out")" = 2 ] || wok=0
( trap '' XFSZ; ulimit -f 1
  "$BIN" --seed 1 --from 0 --to 25 --every 0.25 < /dev/null > "$dir/fdf3.out" 2> "$dir/fdf3.err" )
[ $? -eq 1 ] && [ "$(cat "$dir/fdf3.err")" = "hamlet: cannot write the index" ] &&
    [ "$(sed -n '1p' "$dir/fdf3.out")" = "$FDHDR" ] &&
    [ "$(awk 'END { print NR }' "$dir/fdf3.out")" -lt 12 ] || wok=0
rm -rf "$dir/fdfull" "$dir/fdfull.sheet" "$dir/fdlimit"
if [ "$wok" -eq 1 ]; then
    pass dump-full-disk
else
    fail dump-full-disk "a write that failed was not named, or left a cut frame behind"
    cat "$dir/fdf1.err" "$dir/fdf2.err" "$dir/fdf3.err"
fi

# A row of the index is written out as soon as its frame is, so a
# dump can be watched and one that is cut short names what it wrote.
# The second time here is 2,500,000 s of display away, over a minute
# of work: the first row is in the index long before, while the dump
# is still running. It is then stopped.
# (The index is made here first: the shell that starts the dump may not
# have made it yet when the first look comes, on a busy machine.)
: > "$dir/fdw.out"
"$BIN" --seed 1 --at 1,2500000 < /dev/null > "$dir/fdw.out" 2> /dev/null &
fdw=$!
i=0
while [ "$i" -lt 30 ] && [ "$(awk 'END { print NR }' "$dir/fdw.out")" -lt 2 ]; do
    sleep 1
    i=$((i + 1))
done
wok=0
kill -0 "$fdw" 2> /dev/null &&
    [ "$(sed -n '2p' "$dir/fdw.out" | cut -f1-2)" = "$(printf '0\t1.000')" ] && wok=1
kill "$fdw" 2> /dev/null
wait "$fdw" 2> /dev/null
if [ "$wok" -eq 1 ] && [ "$(awk 'END { print NR }' "$dir/fdw.out")" = 2 ]; then
    pass dump-watch
else
    fail dump-watch "the first row was not out while the dump was running"
fi

# A dump of a world that has stopped: no flag can make one, so
# test/dump_cli.c stops a view's world and hands the view to the CLI's
# own tail. The frames are written all the same, the title alone, and
# the exit is 1 with the reason, as --time does it.
if $hcc -I. -o "$dir/dump_cli" test/dump_cli.c hamlet_world.c $roll_c hamlet_view.c $defs_c $dump_c $dump_l
then
    "$dir/world_error" titleppm "$dir/fdtitle.ppm" < /dev/null > /dev/null 2>&1
    HAMLET_DEFS="$HAMLET_DEFS" "$dir/dump_cli" stopped "$dir/fdstop" \
        > "$dir/fds.out" 2> "$dir/fds.err"
    rc=$?
    if [ "$rc" -eq 1 ] && [ ! -s "$dir/fds.out" ] &&
        [ "$(cat "$dir/fds.err")" = "hamlet: world stopped: no scene to evict" ] &&
        [ "$(awk 'END { print NR }' "$dir/fdstop/index.tsv")" = 3 ] &&
        [ -s "$dir/fdtitle.ppm" ] && cmp -s "$dir/fdstop/frame-00001.ppm" "$dir/fdtitle.ppm"
    then
        pass dump-stopped
    else
        fail dump-stopped "rc=$rc, want the title-only frames, exit 1 and the reason"
        cat "$dir/fds.err"
    fi
    rm -rf "$dir/fdstop"
else
    fail dump-stopped "harness did not compile"
fi

# The dump and the hash are the CLI's own files, but other tools will
# link them, so they too never end the process (the method of
# no-exit-in-lib above). And the three files vigil vendors still need
# nothing from libm: none includes <math.h>, and they link with no
# -lm behind a main that does nothing (a whole object is linked, used
# or not), with the optimizer and the compiler's built-in functions
# off, so that no call is folded away. Only the dump needs libm, for
# vigil's drift: its object asks for lround.
dxok=1
: > "$dir/exits"
for src in hamlet_dump.c hamlet_sha256.c; do
    [ -s "$src" ] || dxok=0
    grep -n -E "$ends" "$src" >> "$dir/exits" 2> /dev/null
    [ $? -eq 1 ] || dxok=0
    if cc -std=c99 -D_POSIX_C_SOURCE=200809L -O2 -c -o "$dir/lib.o" "$src" \
        2> /dev/null && nm -u "$dir/lib.o" > "$dir/lib.sym"
    then
        awk '{ print $NF }' "$dir/lib.sym" | grep -x -E \
            '_?exit|_Exit|quick_exit|abort|__assert_fail|__assert' \
            >> "$dir/exits" && dxok=0
    else
        dxok=0
    fi
done
if [ "$dxok" -eq 1 ]; then
    pass dump-no-exit
else
    fail dump-no-exit "the dump or the hash can end the process"
    cat "$dir/exits"
fi
printf 'int main(void) { return 0; }\n' > "$dir/stub.c"
if ! grep -l '<math\.h>' $lib > "$dir/stub.err" &&
    cc -std=c99 -D_POSIX_C_SOURCE=200809L -O0 -fno-builtin -o "$dir/stub" "$dir/stub.c" $lib 2>> "$dir/stub.err" &&
    [ -s hamlet_dump.c ] &&
    cc -std=c99 -D_POSIX_C_SOURCE=200809L -O2 -c -o "$dir/lib.o" hamlet_dump.c 2> /dev/null &&
    nm -u "$dir/lib.o" | awk '{ print $NF }' | grep -q -x 'lround'
then
    pass lib-no-libm
else
    fail lib-no-libm "a vendored file needs libm, or the dump no longer does"
    sed -n '1,4p' "$dir/stub.err"
fi

# Request 05: the world's tunables, and the batch runner that plays
# many seeds and counts. test/tuning.c holds the library's laws, one a
# mode:
#   table    the tunables by number and name, their defaults and ranges
#   same     no tuning, NULL and the defaults are one world, byte for
#            byte, so nothing moves until something is set
#   effect   each tunable changes the thing it names
#   refuse   a value out of range makes no world and changes no view
#   view     a view carries its tuning into every cycle
# and one more, noworld, which the sheet runs on an empty tables
# directory: a view with no world retries its load once per cycle of
# its own tuned length (R01-1, as view-defs-retry has it on the
# defaults). An open, a tune and two boundaries are four attempts.
tune_modes="table same effect refuse view"
if $hcc -I. -o "$dir/tuning" test/tuning.c hamlet_world.c $roll_c hamlet_view.c $defs_c
then
    for m in $tune_modes; do
        if HAMLET_DEFS="$HAMLET_DEFS" "$dir/tuning" "$m" \
            > "$dir/tune.out" 2> "$dir/tune.err" && [ ! -s "$dir/tune.out" ]
        then
            pass "tune-$m"
        else
            fail "tune-$m" "harness exit $?"
            sed -n '1,4p' "$dir/tune.err"
        fi
    done
    mkdir -p "$dir/nodefs"
    HAMLET_DEFS="$dir/nodefs" "$dir/tuning" noworld \
        > "$dir/tune.out" 2> "$dir/tune.err"
    rc=$?
    tries=$(grep -c 'categories.txt' "$dir/tune.err")
    if [ "$rc" -eq 0 ] && [ ! -s "$dir/tune.out" ] && [ "$tries" -eq 4 ]; then
        pass tune-noworld
    else
        fail tune-noworld "rc=$rc, $tries failed loads, want rc 0 and 4"
        grep -v 'categories.txt' "$dir/tune.err" | sed -n '1,4p'
    fi
else
    for m in $tune_modes noworld; do
        fail "tune-$m" "harness did not compile"
    done
fi

# test/last_act.c: the two fields a reader gets and no rule reads.
# What a creature's mind chose on its last turn, and what refused the
# first step it then tried: a wall, the door cross, another creature,
# the edge; nothing, for a step that was taken; and nothing at all for
# the player's creature.
if $hcc -I. -o "$dir/last_act" test/last_act.c hamlet_world.c $roll_c $defs_c &&
    HAMLET_DEFS="$HAMLET_DEFS" "$dir/last_act" > "$dir/last.out" 2> "$dir/last.err" &&
    [ ! -s "$dir/last.out" ]
then
    pass last-act
else
    fail last-act "a creature's last choice, or what blocked it, is wrong"
    sed -n '1,4p' "$dir/last.err"
fi

# test/batch_unit.c takes the runner's one file with its main renamed
# and holds its laws on traces and boards made by hand:
#   lead        a lead changes hands; a tie is nobody's
#   percentile  the summary's percentiles and shares
#   stuck       criterion 4: a creature that can only wander into walls
#               is said to be stuck at tick k, once; one that sleeps in
#               place is not; nor is one that is fought
#   osc         criterion 4: a two-tile shuffle is said once an episode
#   monitor     the runner's cycle is hamlet_view's, to its last tick,
#               tuned or not, and when a village empties early
#   conserve    a row counts every event the world logged and every
#               creature it made, and says what a late reader lost
#   ends        how a cycle ended, from which tick a side was gone and
#               how often the lead changed, from populations put there
#               by hand
#   collect     what workers write down their pipes is kept whole, and
#               a pipe that ends inside a record fails the run
#   world       world mode plays the plain world
#   stopped     a world that stops ends its cycle as an error
#   rows        a rows file read back by its column names
bu_modes="lead percentile stuck osc monitor conserve ends collect world stopped rows"
# (Request E1-01: the runner's main hands --mode plate to
# tools/batch_plate.c, so the runner now links the plate, and
# athanor's chunk.c with NDEBUG as the Makefile builds it.)
if [ ! -f hamlet_tables_embed.h ]; then
    python3 scripts/embed_defs.py defs hamlet_defs_embed.h hamlet_tables_embed.h
fi
if $hcc -DNDEBUG -I. -Itools -o "$dir/batch_unit" test/batch_unit.c tools/batch_plate.c \
    hamlet_world.c $roll_c hamlet_view.c $defs_c hamlet_sha256.c hamlet_tables.c \
    hamlet_ground.c hamlet_path.c hamlet_plate_matter.c hamlet_matter.c hamlet_fell.c hamlet_hinge.c hamlet_skill.c hamlet_plate_work.c hamlet_plate.c hamlet_plate_tick.c \
    hamlet_plate_text.c vendor/athanor/chunk.c -lm
then
    mkdir -p "$dir/burows"
    for m in $bu_modes; do
        if HAMLET_DEFS="$HAMLET_DEFS" "$dir/batch_unit" "$m" "$dir/burows" \
            > "$dir/bu.out" 2> "$dir/bu.err" && [ ! -s "$dir/bu.out" ]
        then
            pass "batch-$m"
        else
            fail "batch-$m" "harness exit $?"
            sed -n '1,4p' "$dir/bu.err"
        fi
    done
else
    for m in $bu_modes; do
        fail "batch-$m" "harness did not compile"
    done
fi

# The command itself.
#   bt_run NAME ARGS   run it; stdout to $dir/NAME.out, stderr to
#                      $dir/NAME.err, the exit code to $rc
#   bt_get FILE KEY    the value on the summary line that starts KEY
#   bt_refused MSG ARGS   0 if those flags exit 1 with exactly MSG on
#                         stderr and nothing on stdout
bt_run() {
    btn=$dir/$1
    shift
    "$BATCH" "$@" < /dev/null > "$btn.out" 2> "$btn.err"
    rc=$?
}
bt_get() {
    awk -F'\t' -v k="$2" '$1 == k { print $2 }' "$1"
}
bt_refused() {
    btmsg=$1
    shift
    "$BATCH" "$@" < /dev/null > "$dir/btr.out" 2> "$dir/btr.err"
    [ $? -eq 1 ] && [ ! -s "$dir/btr.out" ] &&
        [ "$(cat "$dir/btr.err")" = "$btmsg" ]
}
BTCLOCK='^hamlet-batch: [0-9]+ ticks in [0-9]+\.[0-9][0-9] s, [0-9]+ ticks a second$'

# Criterion 2. test/faction_cycle.c plays base seed 1 for 192 cycles
# through a hamlet_view (its output is still in $dir from
# faction-cycle-8h above). The runner, on the same cycles with its own
# loop, counts the same four outcomes and the same eliminations, and
# its median first-zero tick is the harness's median.
bt_run b192 --seeds 1..1 --cycles 192 --rows "$dir/b192.tsv"
fc_get() {
    awk -v k="$1" '$1 == k { print $2 }' "$dir/faction_cycle.out"
}
if [ "$rc" -eq 0 ] && [ -n "$(fc_get both_survive_600)" ] &&
    [ "$(bt_get "$dir/b192.out" cycles)" = "$(fc_get cycles)" ] &&
    [ "$(bt_get "$dir/b192.out" outcome_both)" = "$(fc_get both_survive_600)" ] &&
    [ "$(bt_get "$dir/b192.out" outcome_f0)" = "$(fc_get win_faction0)" ] &&
    [ "$(bt_get "$dir/b192.out" outcome_f1)" = "$(fc_get win_faction1)" ] &&
    [ "$(bt_get "$dir/b192.out" outcome_none)" = "$(fc_get both_dead)" ] &&
    [ "$(bt_get "$dir/b192.out" first_zero_cycles)" = "$(fc_get cycles_with_elim)" ] &&
    [ "$(bt_get "$dir/b192.out" first_zero_median)" = "$(fc_get median_elim_tick)" ] &&
    [ "$(bt_get "$dir/b192.out" outcome_error)" = 0 ]
then
    pass batch-faction-cycle
else
    fail batch-faction-cycle "rc=$rc, the runner and test/faction_cycle.c disagree on seed 1 x 192"
    sed -n '1,8p' "$dir/faction_cycle.out"
    grep -E '^(cycles|outcome_|first_zero_cycles|first_zero_median)' "$dir/b192.out"
fi

# Criterion 3: the same bytes from two runs, and from one process,
# four, five, and more than there are seeds: rows, reports and stdout.
# The one line with a clock in it is on stderr and nowhere else.
dok=1
for j in 1 1b 4 5 64; do
    bt_run "bd$j" --seeds 3..14 --cycles 4 -j "${j%b}" \
        --rows "$dir/bd$j.tsv" --reports "$dir/bd$j.rep"
    [ "$rc" -eq 0 ] && [ -s "$dir/bd$j.tsv" ] && [ -s "$dir/bd$j.rep" ] &&
        [ "$(awk 'END { print NR }' "$dir/bd$j.err")" = 1 ] &&
        grep -q -E "$BTCLOCK" "$dir/bd$j.err" || dok=0
    [ "$j" = 1 ] && continue
    cmp -s "$dir/bd1.out" "$dir/bd$j.out" && cmp -s "$dir/bd1.tsv" "$dir/bd$j.tsv" &&
        cmp -s "$dir/bd1.rep" "$dir/bd$j.rep" || dok=0
done
# The clock's line counts the ticks of every row, as the summary does.
[ "$(sed 's/^hamlet-batch: \([0-9]*\) ticks in .*/\1/' "$dir/bd1.err")" = \
    "$(bt_get "$dir/bd1.out" ticks)" ] || dok=0
grep -q 'second' "$dir/bd1.out" "$dir/bd1.tsv" "$dir/bd1.rep" && dok=0
if [ "$dok" -eq 1 ]; then
    pass batch-determinism
else
    fail batch-determinism "two runs, or -j 1 and -j N, do not give the same bytes"
    cat "$dir/bd4.err"
fi

# A worker that dies takes the run with it: exit 1 and a reason, no
# summary and no rows file that might be taken for a whole one. The
# workers are stopped here by a limit of one second of processor time
# on a run that needs many times that; the parent needs next to none.
( ulimit -t 1
  "$BATCH" --seeds 1..3000 --cycles 8 -j 2 --rows "$dir/bdie.tsv" \
      < /dev/null > "$dir/bdie.out" 2> "$dir/bdie.err" )
if [ $? -eq 1 ] && [ ! -s "$dir/bdie.out" ] && [ ! -e "$dir/bdie.tsv" ] &&
    [ "$(cat "$dir/bdie.err")" = "hamlet-batch: the run failed: a worker stopped or memory ran out" ]
then
    pass batch-worker-dies
else
    fail batch-worker-dies "a dead worker did not fail the run by name"
    cat "$dir/bdie.err"
fi

# The rows file: lines of settings behind "# ", one line of column
# names, and a line for each cycle in seed and cycle order. Every
# field is a whole number, but the outcome, which is one of five
# words, and the two ticks that may be "-". The summary is worked out
# from the rows and nothing else: its cycles, ticks and events are
# their sums. The reports file has a line for each stuck and osc the
# rows count, in order.
BTCOLS=$(printf 'seed\tcycle\tcycle_seed\tend_tick\toutcome\tfirst_zero_tick\tgone_tick\tpeak_pop\tfinal_f0\tfinal_f1\tlead_changes\tn_spawn\tn_create\tn_fight\tn_die\tn_grow\tn_evict\tn_eat\tn_sleep\tn_flee\tverbs_seen\tlost\tcreatures\tcreature_ticks\tf0_ticks\tf1_ticks\tstuck\tstuck_longest\tstuck_ticks\tstuck_act_none\tstuck_act_flee\tstuck_act_eat\tstuck_act_sleep\tstuck_act_fight\tstuck_act_wander\tstuck_by_none\tstuck_by_wall\tstuck_by_corridor\tstuck_by_creature\tstuck_by_edge\tosc')
BTREPS=$(printf 'seed\tcycle\ttick\tdetector\tid\tkind\tx\ty\tlast_act\tblocked')
grep -v '^#' "$dir/bd1.tsv" > "$dir/bd1.body"
if [ "$(sed -n '1p' "$dir/bd1.tsv")" = "# hamlet-batch rows, one line for each cycle" ] &&
    [ "$(grep '^# ' "$dir/bd1.tsv" | sed -n '2,$p' | tr '\n' ';')" = "$(printf '# mode\tdisplay;# seeds\t3..14;# cycles_per_seed\t4;# stuck_k\t100;# osc_m\t8;')" ] &&
    [ "$(sed -n '1,5p' "$dir/bd1.out" | tr '\n' ';')" = "$(printf 'mode\tdisplay;seeds\t3..14;cycles_per_seed\t4;stuck_k\t100;osc_m\t8;')" ] &&
    [ "$(sed -n '1p' "$dir/bd1.body")" = "$BTCOLS" ] &&
    [ "$(sed -n '1p' "$dir/bd1.rep")" = "$BTREPS" ] &&
    awk -F'\t' -v out="$dir/bd1.out" '
        function want(k,    line, f) {
            while ((getline line < out) > 0) {
                split(line, f, "\t")
                if (f[1] == k) { close(out); return f[2] }
            }
            close(out)
            return "?"
        }
        NR == 1 { next }
        NF != 41 { bad = 1 }
        {
            for (i = 1; i <= NF; i++) {
                if (i == 5) {
                    if ($i !~ /^(both|f0|f1|none|error)$/) bad = 1
                } else if ((i == 6 || i == 7) && $i == "-") {
                    continue
                } else if ($i !~ /^[0-9]+$/) {
                    bad = 1
                }
            }
            seed = $1 + 0; cyc = $2 + 0
            if (NR > 2 && !(seed > ps || (seed == ps && cyc == pc + 1))) bad = 1
            ps = seed; pc = cyc
            rows++; ticks += $4
            for (i = 12; i <= 20; i++) events += $i
            stuck += $27; osc += $41
        }
        END {
            if (rows != 48 || want("cycles") != rows || want("ticks") != ticks ||
                want("events") != events || want("stuck") != stuck ||
                want("osc") != osc)
                bad = 1
            exit bad
        }' "$dir/bd1.body" &&
    [ "$(awk 'END { print NR - 1 }' "$dir/bd1.rep")" = \
        "$(( $(bt_get "$dir/bd1.out" stuck) + $(bt_get "$dir/bd1.out" osc) ))" ] &&
    awk -F'\t' 'NR > 1 && (NF != 10 || $4 !~ /^(stuck|osc)$/ || $6 != "folk") { bad = 1 }
        END { exit bad }' "$dir/bd1.rep" &&
    sed -n '2,$p' "$dir/bd1.rep" | sort -t "$(printf '\t')" -c -k1,1n -k2,2n -k3,3n -k4,4r -k5,5n
then
    pass batch-files
else
    fail batch-files "the rows, the reports or the summary are not as laid down"
fi

# The summary is worked out from the rows and from nothing else. Here
# every one of its lines is worked out again from the rows file, by
# other code in another language, for the 192 cycles of seed 1 (which
# have every kind of ending but an empty village) and for the run
# above: counts, shares and means to the nearest thousandth,
# percentiles by sorted[n * p / 100], events for each verb and per
# 1,000 ticks, and the detectors' totals. A line the recount does not
# know fails it, so no metric goes unchecked.
cat > "$dir/recount.py" <<'PY'
import sys
lines = [l.rstrip("\n").split("\t") for l in open(sys.argv[1]) if not l.startswith("#")]
head, rows = lines[0], [dict(zip(lines[0], r)) for r in lines[1:]]
got = [l.rstrip("\n").split("\t") for l in open(sys.argv[2])]
settings = ("mode", "seeds", "cycles_per_seed", "ticks_per_seed", "stuck_k", "osc_m", "set")
got = {k: v for k, v in got if k not in settings}
n = len(rows)
def col(k):
    return [int(r[k]) for r in rows]
def milli(a, b):
    v = (a * 1000 + b // 2) // b
    return "%d.%03d" % (v // 1000, v % 1000)
def pct(vals, p):
    return sorted(vals)[len(vals) * p // 100]
def three(stem, vals, as_milli=False):
    for p, name in ((10, "p10"), (50, "median"), (90, "p90")):
        if not vals:
            want[stem + "_" + name] = "-"
        elif as_milli:
            v = pct(vals, p)
            want[stem + "_" + name] = "%d.%03d" % (v // 1000, v % 1000)
        else:
            want[stem + "_" + name] = str(pct(vals, p))
want = {"cycles": str(n)}
ticks = sum(col("end_tick"))
want["ticks"] = str(ticks)
for o in ("both", "f0", "f1", "none", "error"):
    c = sum(r["outcome"] == o for r in rows)
    want["outcome_" + o] = str(c)
    want["share_" + o] = milli(c, n)
fz = [int(r["first_zero_tick"]) for r in rows if r["first_zero_tick"] != "-"]
want["first_zero_cycles"] = str(len(fz))
want["first_zero_share"] = milli(len(fz), n)
three("first_zero", fz)
want["first_zero_before_100"] = str(sum(v < 100 for v in fz))
want["first_zero_before_100_share"] = milli(sum(v < 100 for v in fz), n)
gone = [int(r["gone_tick"]) for r in rows if r["gone_tick"] != "-"]
want["gone_cycles"] = str(len(gone))
three("gone", gone)
lead = col("lead_changes")
want["lead_changes"] = str(sum(lead))
want["lead_changes_mean"] = milli(sum(lead), n)
want["lead_change_cycles"] = str(sum(v > 0 for v in lead))
want["lead_change_share"] = milli(sum(v > 0 for v in lead), n)
dom = []
for a, b in zip(col("f0_ticks"), col("f1_ticks")):
    if a + b > 0:
        dom.append((max(a, b) * 1000 + (a + b) // 2) // (a + b))
three("dominance", dom, True)
want["peak_pop_mean"] = milli(sum(col("peak_pop")), n)
want["final_pop_mean"] = milli(sum(col("final_f0")) + sum(col("final_f1")), n)
want["creatures"] = str(sum(col("creatures")))
want["creature_ticks"] = str(sum(col("creature_ticks")))
verbs = [h for h in head if h.startswith("n_")]
want["events"] = str(sum(sum(col(v)) for v in verbs))
want["events_lost"] = str(sum(col("lost")))
for v in verbs:
    want[v] = str(sum(col(v)))
    want["per_1000_ticks_" + v[2:]] = milli(sum(col(v)) * 1000, ticks)
stuck = col("stuck")
want["stuck"] = str(sum(stuck))
want["stuck_mean"] = milli(sum(stuck), n)
want["stuck_cycles"] = str(sum(v > 0 for v in stuck))
three("stuck_longest", col("stuck_longest"))
want["stuck_longest_max"] = str(max(col("stuck_longest")))
want["stuck_ticks"] = str(sum(col("stuck_ticks")))
want["stuck_ticks_share"] = milli(sum(col("stuck_ticks")), sum(col("creature_ticks")))
for h in head:
    if h.startswith("stuck_act_") or h.startswith("stuck_by_"):
        want[h] = str(sum(col(h)))
osc = col("osc")
want["osc"] = str(sum(osc))
want["osc_mean"] = milli(sum(osc), n)
want["osc_cycles"] = str(sum(v > 0 for v in osc))
bad = [k for k in want if got.get(k) != want[k]] + [k for k in got if k not in want]
for k in bad[:8]:
    sys.stderr.write("%s: summary %r, recount %r\n" % (k, got.get(k), want.get(k)))
sys.exit(1 if bad or len(want) < 70 else 0)
PY
if python3 "$dir/recount.py" "$dir/b192.tsv" "$dir/b192.out" 2> "$dir/recount.err" &&
    python3 "$dir/recount.py" "$dir/bd1.tsv" "$dir/bd1.out" 2>> "$dir/recount.err"
then
    pass batch-summary
else
    fail batch-summary "a line of the summary is not what the rows give"
    cat "$dir/recount.err"
fi

# Criterion 5: --set runs the same cycles with one of the world's
# numbers changed. With agg_fight at 0 every creature will fight, and
# the outcomes of seed 1's 192 cycles are others; the run says what it
# was set to, on stdout and in its rows. A value that is the default
# is no setting at all: the same bytes as a run without it.
bt_run bset --seeds 1..1 --cycles 192 --set agg_fight=0 --rows "$dir/bset.tsv"
set_rc=$rc
bt_run bdef --seeds 1..1 --cycles 192 --set agg_fight=50 --set hp_start=6 --rows "$dir/bdef.tsv"
bt_run btwo --seeds 1..2 --cycles 1 --set cycle_ticks=40 --set hp_start=9
outcomes() {
    grep '^outcome_' "$1" | tr '\n' ' '
}
if [ "$set_rc" -eq 0 ] && [ "$rc" -eq 0 ] &&
    [ "$(outcomes "$dir/bset.out")" != "$(outcomes "$dir/b192.out")" ] &&
    [ "$(bt_get "$dir/bset.out" cycles)" = 192 ] &&
    [ "$(grep -c '^set' "$dir/bset.out")" = 1 ] &&
    [ "$(bt_get "$dir/bset.out" set)" = "agg_fight=0" ] &&
    grep -q "^# set$(printf '\t')agg_fight=0\$" "$dir/bset.tsv" &&
    cmp -s "$dir/bdef.out" "$dir/b192.out" && cmp -s "$dir/bdef.tsv" "$dir/b192.tsv" &&
    [ "$(grep '^set' "$dir/btwo.out" | tr '\n' ';')" = "$(printf 'set\thp_start=9;set\tcycle_ticks=40;')" ] &&
    [ "$(bt_get "$dir/btwo.out" ticks)" = 80 ]
then
    pass batch-set
else
    fail batch-set "--set did not change the run, or did not say so"
    outcomes "$dir/bset.out"
fi

# World mode: a bare world for --ticks ticks, one row a seed, with no
# spacing of founders and no reroll. Its final populations are those
# of the chars section bin/hamlet dumps for that seed and tick count.
bt_run bw --mode world --seeds 1..4 --ticks 200 --rows "$dir/bw.tsv"
wok=1
[ "$rc" -eq 0 ] && [ "$(bt_get "$dir/bw.out" mode)" = world ] &&
    [ "$(bt_get "$dir/bw.out" ticks_per_seed)" = 200 ] &&
    [ "$(bt_get "$dir/bw.out" cycles)" = 4 ] &&
    [ "$(bt_get "$dir/bw.out" ticks)" = 800 ] || wok=0
for seed in 1 2 3 4; do
    "$BIN" --seed "$seed" --ticks 200 < /dev/null 2> /dev/null |
        awk '/^log/ { on = 0 } on && $8 == 0 && $9 == 0 { n[$2]++ }
             /^chars/ { on = 1 } END { print n[0] + 0, n[1] + 0 }' > "$dir/bw.want"
    grep -v '^#' "$dir/bw.tsv" |
        awk -F'\t' -v s="$seed" '$1 == s { print $9, $10, $2, $3, $4 }' > "$dir/bw.got"
    [ "$(cat "$dir/bw.got")" = "$(cat "$dir/bw.want") 1 $seed 200" ] || wok=0
done
# A village that empties does not end a bare world: with one blow a
# kill and nobody born, the founders are gone in a few ticks and the
# world is played out to its last tick all the same.
bt_run bw2 --mode world --seeds 1..5 --ticks 300 --set agg_fight=0 \
    --set str_start=50 --set spawn_mod=1000000 --rows "$dir/bw2.tsv"
[ "$rc" -eq 0 ] && [ "$(bt_get "$dir/bw2.out" outcome_none)" = 5 ] &&
    [ "$(bt_get "$dir/bw2.out" ticks)" = 1500 ] &&
    [ "$(bt_get "$dir/bw2.out" first_zero_p90)" -lt 100 ] || wok=0
# The defaults: 5,000 ticks in world mode; seeds 1 to 1000 and 8 cycles
# in display mode (tried with cycles of one tick, to be quick).
bt_run bw3 --mode world --seeds 7..7
[ "$rc" -eq 0 ] && [ "$(bt_get "$dir/bw3.out" ticks)" = 5000 ] &&
    [ "$(bt_get "$dir/bw3.out" ticks_per_seed)" = 5000 ] || wok=0
# --seeds A alone is the one seed A.
bt_run bw3b --mode world --seeds 7
[ "$rc" -eq 0 ] && [ "$(bt_get "$dir/bw3b.out" seeds)" = 7..7 ] &&
    cmp -s "$dir/bw3.out" "$dir/bw3b.out" || wok=0
bt_run bw4 --set cycle_ticks=1
[ "$rc" -eq 0 ] && [ "$(bt_get "$dir/bw4.out" mode)" = display ] &&
    [ "$(bt_get "$dir/bw4.out" seeds)" = 1..1000 ] &&
    [ "$(bt_get "$dir/bw4.out" cycles_per_seed)" = 8 ] &&
    [ "$(bt_get "$dir/bw4.out" cycles)" = 8000 ] &&
    [ "$(bt_get "$dir/bw4.out" ticks)" = 8000 ] || wok=0
# --stuck and --osc are the detectors' k and m: a shorter wait and a
# shorter shuffle are found more often, and the run says what it used.
bt_run bw5 --seeds 3..14 --cycles 4 --stuck 30 --osc 4
[ "$rc" -eq 0 ] && [ "$(bt_get "$dir/bw5.out" stuck_k)" = 30 ] &&
    [ "$(bt_get "$dir/bw5.out" osc_m)" = 4 ] &&
    [ "$(bt_get "$dir/bw5.out" stuck)" -gt "$(bt_get "$dir/bd1.out" stuck)" ] &&
    [ "$(bt_get "$dir/bw5.out" osc)" -gt "$(bt_get "$dir/bd1.out" osc)" ] &&
    [ "$(bt_get "$dir/bw5.out" events)" = "$(bt_get "$dir/bd1.out" events)" ] || wok=0
if [ "$wok" -eq 1 ]; then
    pass batch-world-mode
else
    fail batch-world-mode "rc=$rc, world mode's rows are not bin/hamlet's worlds"
    cat "$dir/bw.got" "$dir/bw.want"
fi

# --compare sets two rows files side by side: each metric of the
# summary for both, and the second less the first. A file against
# itself is all zeros; the default run against the agg_fight run shows
# the outcomes that moved, as the two summaries have them.
"$BATCH" --compare "$dir/b192.tsv" "$dir/b192.tsv" > "$dir/bc0.out" 2> "$dir/bc0.err"
c0=$?
"$BATCH" --compare "$dir/b192.tsv" "$dir/bset.tsv" > "$dir/bc1.out" 2> "$dir/bc1.err"
c1=$?
# A file from a build with fewer columns (here the first eleven of the
# second file): what it lacks is "-" for it and for the difference.
grep -v '^#' "$dir/bset.tsv" | cut -f1-11 > "$dir/bc.few"
"$BATCH" --compare "$dir/b192.tsv" "$dir/bc.few" > "$dir/bc2.out" 2> "$dir/bc2.err"
c2=$?
grep -v -E '^(mode|seeds|cycles_per_seed|stuck_k|osc_m|set)	' "$dir/b192.out" > "$dir/bc.a"
grep -v -E '^(mode|seeds|cycles_per_seed|stuck_k|osc_m|set)	' "$dir/bset.out" > "$dir/bc.b"
if [ "$c0" -eq 0 ] && [ "$c1" -eq 0 ] && [ ! -s "$dir/bc0.err" ] && [ ! -s "$dir/bc1.err" ] &&
    [ "$c2" -eq 0 ] && [ ! -s "$dir/bc2.err" ] &&
    [ "$(awk -F'\t' '$1 == "osc" || $1 == "stuck_mean" || $1 == "n_fight" { print $3 $4 }' "$dir/bc2.out" | tr '\n' ' ')" = "-- -- -- " ] &&
    [ "$(awk -F'\t' '$1 == "osc" { print ($2 != "-") }' "$dir/bc2.out")" = 1 ] &&
    [ "$(awk -F'\t' '$1 == "lead_changes" { print ($3 != "-" && $4 != "-") }' "$dir/bc2.out")" = 1 ] &&
    [ "$(sed -n '1p' "$dir/bc1.out")" = "$(printf 'metric\ta\tb\tb_less_a')" ] &&
    [ "$(sed -n '2,$p' "$dir/bc0.out" | cut -f1,2)" = "$(cat "$dir/bc.a")" ] &&
    sed -n '2,$p' "$dir/bc0.out" | awk -F'\t' '
        $4 != "0" && $4 != "0.000" && !($4 == "-" && $2 == "-") { bad = 1 }
        $1 == "cycles" && $2 == 192 { seen = 1 }
        END { exit bad || !seen }' &&
    [ "$(sed -n '2,$p' "$dir/bc1.out" | cut -f1,2)" = "$(cat "$dir/bc.a")" ] &&
    [ "$(sed -n '2,$p' "$dir/bc1.out" | cut -f1,3)" = "$(cat "$dir/bc.b")" ] &&
    sed -n '2,$p' "$dir/bc1.out" | awk -F'\t' '
        function num(s) { return s == "-" ? 0 : s + 0 }
        $2 == "-" || $3 == "-" { if ($4 != "-") bad = 1; next }
        { d = num($3) - num($2); if (d < 0) d = -d; e = num($4); if (e < 0) e = -e
          if (d - e > 0.0005 || e - d > 0.0005) bad = 1
          if ((num($3) < num($2)) != ($4 ~ /^-/)) bad = 1
          if ($1 == "outcome_both" && $4 == 0) bad = 1 }
        END { exit bad }'
then
    pass batch-compare
else
    fail batch-compare "--compare did not set the two summaries side by side"
    cat "$dir/bc0.err" "$dir/bc1.err"
fi

# Refusals, each by name on stderr with exit 1 and nothing on stdout.
# What is echoed from the command line is escaped (CONTRACT 14). A
# misuse prints the usage lines after its complaint.
BTUSAGE="usage: hamlet-batch [--mode display] [--seeds A..B] [--cycles K] [-j N]
                    [--rows PATH] [--reports PATH] [--set NAME=VALUE]...
                    [--stuck K] [--osc M]
       hamlet-batch --mode world [--seeds A..B] [--ticks N] [the same]
       hamlet-batch --mode plate [--seeds A..B] [--days N] [-j N] [--rows PATH]
                    [--ledger] [--stuck K] [--osc M] [--edition NAME]
       hamlet-batch --compare A.tsv B.tsv
       hamlet-batch -h | --help"
rok=1
bt_refused "hamlet-batch: unknown flag: --frob
$BTUSAGE" --frob || rok=0
bt_refused "hamlet-batch: unexpected operand: 12
$BTUSAGE" --seeds 1..2 12 || rok=0
for flag in --mode --seeds --cycles --ticks -j --rows --reports --set --stuck --osc; do
    bt_refused "hamlet-batch: missing value for: $flag" --seeds 1..1 $flag || rok=0
done
for bad in 5..1 x 1.. ..5 1..x -1..3 1...3 '1 ..2' 2147483648 ''; do
    bt_refused "hamlet-batch: bad seeds, want A..B: $bad" --seeds "$bad" || rok=0
done
for bad in 0 -1 x 1.5 1000001 ''; do
    bt_refused "hamlet-batch: bad cycles: $bad" --cycles "$bad" || rok=0
done
bt_refused "hamlet-batch: bad ticks: 0" --mode world --ticks 0 || rok=0
bt_refused "hamlet-batch: bad ticks: 10000001" --mode world --ticks 10000001 || rok=0
bt_refused "hamlet-batch: bad -j, want 1 to 64: 0" -j 0 || rok=0
bt_refused "hamlet-batch: bad -j, want 1 to 64: 65" -j 65 || rok=0
bt_refused "hamlet-batch: bad --stuck: 0" --stuck 0 || rok=0
bt_refused "hamlet-batch: bad --osc, want 4 to 64: 3" --osc 3 || rok=0
bt_refused "hamlet-batch: bad --osc, want 4 to 64: 65" --osc 65 || rok=0
bt_refused "hamlet-batch: bad mode, want display, world or plate: view" --mode view || rok=0
bt_refused "hamlet-batch: unknown name in --set: speed=3" --set speed=3 || rok=0
bt_refused "hamlet-batch: bad --set, want NAME=VALUE: agg_fight" --set agg_fight || rok=0
bt_refused "hamlet-batch: bad --set, want NAME=VALUE: =3" --set =3 || rok=0
btlong=a_name_that_is_much_longer_than_any_tunable_could_ever_be_named
bt_refused "hamlet-batch: bad --set, want NAME=VALUE: $btlong=3" --set "$btlong=3" || rok=0
bt_refused "hamlet-batch: spawn_mod must be a whole number from 1 to 1000000: spawn_mod=0" --set spawn_mod=0 || rok=0
bt_refused "hamlet-batch: agg_fight must be a whole number from 0 to 101: agg_fight=102" --set agg_fight=102 || rok=0
bt_refused "hamlet-batch: hp_start must be a whole number from 1 to 1000: hp_start=-4" --set hp_start=-4 || rok=0
bt_refused "hamlet-batch: hp_start must be a whole number from 1 to 1000: hp_start=" --set hp_start= || rok=0
bt_refused "hamlet-batch: hp_start must be a whole number from 1 to 1000: hp_start=6x" --set hp_start=6x || rok=0
bt_refused "hamlet-batch: cycle_ticks is for --mode display; a bare world has no cycle" \
    --mode world --set cycle_ticks=40 || rok=0
# One file cannot be both: by the same words, and by two names of a
# file that is there. Nothing is run and neither is written.
: > "$dir/btone"
ln "$dir/btone" "$dir/bttwo"
bt_refused "hamlet-batch: --rows and --reports name the same file: $dir/btnew" \
    --seeds 1..1 --cycles 1 --rows "$dir/btnew" --reports "$dir/btnew" || rok=0
bt_refused "hamlet-batch: --rows and --reports name the same file: $dir/bttwo" \
    --seeds 1..1 --cycles 1 --rows "$dir/btone" --reports "$dir/bttwo" || rok=0
[ ! -e "$dir/btnew" ] && [ ! -s "$dir/btone" ] || rok=0
bt_refused "hamlet-batch: --cycles is for --mode display; world mode takes --ticks" \
    --mode world --cycles 3 || rok=0
bt_refused "hamlet-batch: --ticks is for --mode world; display mode takes --cycles" \
    --ticks 50 || rok=0
bt_refused "hamlet-batch: --compare takes two rows files" --compare "$dir/b192.tsv" || rok=0
bt_refused "hamlet-batch: --compare goes with no other flag" \
    --seeds 1..2 --compare "$dir/b192.tsv" "$dir/b192.tsv" || rok=0
bt_refused "hamlet-batch: cannot read: $dir/none.tsv" --compare "$dir/b192.tsv" "$dir/none.tsv" || rok=0
bt_refused "hamlet-batch: not a rows file at line 1: $dir/bd1.rep" \
    --compare "$dir/b192.tsv" "$dir/bd1.rep" || rok=0
: > "$dir/btempty.tsv"
bt_refused "hamlet-batch: not a rows file at line 1: $dir/btempty.tsv" \
    --compare "$dir/btempty.tsv" "$dir/b192.tsv" || rok=0
bt_refused "hamlet-batch: 1000001 cycles is over the limit of 1000000" \
    --seeds 0..1000000 --cycles 1 || rok=0
printf 'seed\tcycle\tend_tick\toutcome\tn_fight\n1\t1\t600\tboth\t9000000000000\n1\t2\t600\tboth\t9\n' > "$dir/bthuge.tsv"
bt_refused "hamlet-batch: the rows' numbers are too large to add up" \
    --compare "$dir/b192.tsv" "$dir/bthuge.tsv" || rok=0
bt_refused 'hamlet-batch: bad seeds, want A..B: 1\0122' --seeds "$(printf '1\n2')" || rok=0
: > "$dir/btfile"
"$BATCH" --seeds 1..1 --cycles 1 --rows "$dir/btfile/rows.tsv" > "$dir/btr.out" 2> "$dir/btr.err"
[ $? -eq 1 ] && [ ! -s "$dir/btr.out" ] &&
    [ "$(sed -n '1p' "$dir/btr.err")" = "hamlet-batch: cannot write: $dir/btfile/rows.tsv" ] || rok=0
"$BATCH" --seeds 1..1 --cycles 1 --reports "$dir/btfile/reps.tsv" > "$dir/btr.out" 2> "$dir/btr.err"
[ $? -eq 1 ] && [ ! -s "$dir/btr.out" ] &&
    [ "$(sed -n '1p' "$dir/btr.err")" = "hamlet-batch: cannot write: $dir/btfile/reps.tsv" ] || rok=0
# Somewhere to print that fills up: the summary, a comparison and the
# help are each more than one block, so with a file limited to one
# (and the signal that raises ignored, as for dump-full-disk) each is
# cut short, and the exit is 1 with the reason, not 0 with a short
# file that looks whole.
for what in summary comparison help; do
    case $what in
    summary) set -- --seeds 1..1 --cycles 1 ;;
    comparison) set -- --compare "$dir/b192.tsv" "$dir/bset.tsv" ;;
    help) set -- --help ;;
    esac
    ( trap '' XFSZ; ulimit -f 1
      "$BATCH" "$@" < /dev/null > "$dir/btfull.out" 2> "$dir/btfull.err" )
    [ $? -eq 1 ] && [ "$(wc -c < "$dir/btfull.out" | tr -d ' ')" -le 1024 ] &&
        [ "$(grep -v ' ticks a second$' "$dir/btfull.err")" = "hamlet-batch: cannot write the $what" ] || rok=0
done
if [ "$rok" -eq 1 ]; then
    pass batch-refusals
else
    fail batch-refusals "a bad flag was taken, or not refused by name"
    cat "$dir/btr.err"
fi

# Help is not misuse: the usage lines and what the flags are, on
# stdout, exit 0. It lists every tunable with its range and default,
# from the library's own table. And the runner is a source: it reads
# nothing from stdin (what follows it there finds every byte).
"$BATCH" --help > "$dir/bh.out" 2> "$dir/bh.err"
h1=$?
"$BATCH" -h > "$dir/bh2.out" 2> /dev/null
h2=$?
hok=1
[ "$h1" -eq 0 ] && [ "$h2" -eq 0 ] && [ ! -s "$dir/bh.err" ] && cmp -s "$dir/bh.out" "$dir/bh2.out" &&
    [ "$(sed -n '1,8p' "$dir/bh.out")" = "$BTUSAGE" ] || hok=0
for want in 'hp_start     1 to 1000 (6)' 'str_start    0 to 1000 (2)' \
    'grow_every   1 to 1000000 (10)' 'spawn_mod    1 to 1000000 (8)' \
    'village_cap  0 to 64 (16)' 'agg_fight    0 to 101 (50)' \
    'cycle_ticks  1 to 10000000 (600)' '--rows PATH' '--reports PATH' \
    '--stuck K' '--osc M' '--compare A.tsv B.tsv' 'seeds 1..1000, 8' \
    'stuck (100; 1 or more)' 'oscillation (8; 4 to 64)' \
    '(or the one seed A)' 'up to N processes'; do
    grep -q -F -- "$want" "$dir/bh.out" || hok=0
done
printf 'create\nlook\n' > "$dir/bt.in"
( "$BATCH" --seeds 1..1 --cycles 1 > /dev/null 2>&1; cat ) < "$dir/bt.in" > "$dir/bt.left"
cmp -s "$dir/bt.left" "$dir/bt.in" || hok=0
if [ "$hok" -eq 1 ]; then
    pass batch-help
else
    fail batch-help "--help is not the usage and the flags, or stdin was read"
fi

# Request 06: the world's dice are hamlet_roll, a pure function of a
# draw's name, (seed, tick, who, why), and of n. test/roll.c holds the
# function by itself, a law a mode:
#   known   answers pinned before the C was written
#   dist    criterion 5: the outcomes of n = 7 come up evenly as each
#           argument counts up; n = 1; a large n
#   pairs   a roll says nothing of the next tick's or the next id's
#   bits    every bit of every argument counts; who is not why
#   scale   n is not part of the name
#   keys    scene and tile keys: distinct in their range, laid out and
#           wrapping as hamlet_roll.h says
roll_modes="known dist pairs bits scale keys"
roll_built=0
if [ -n "$roll_c" ] && $hcc -I. -o "$dir/roll" test/roll.c $roll_c
then
    roll_built=1
    for m in $roll_modes; do
        if "$dir/roll" "$m" > "$dir/roll.out" 2> "$dir/roll.err" &&
            [ ! -s "$dir/roll.out" ]
        then
            pass "roll-$m"
        else
            fail "roll-$m" "harness exit $?"
            sed -n '1,4p' "$dir/roll.err"
        fi
    done
else
    for m in $roll_modes; do
        fail "roll-$m" "harness did not compile"
    done
fi

# The model. hamlet_roll is worked out here once more, in another
# language, from the words of hamlet_roll.h alone, for the names of
# the known answers and 40,000 others: whole 64-bit words, small
# numbers, and the names a world draws with over its whole life (any
# seed, ticks to ten million, ids and keys, the six purposes). So are
# 3,000 scene keys and tile keys, in the range, at its edges and past
# them. The model's own mixer is first held to SplitMix64's published
# outputs, so that the two do not simply agree on a mistake.
cat > "$dir/roll_model.py" <<'PY'
import sys
M = (1 << 64) - 1

def mix(z):
    z = ((z ^ (z >> 30)) * 0xbf58476d1ce4e5b9) & M
    z = ((z ^ (z >> 27)) * 0x94d049bb133111eb) & M
    return z ^ (z >> 31)

# SplitMix64 from state 0, its first three outputs (Vigna's
# splitmix64.c): the state steps by the start constant, and mix is
# what it puts out.
x, outs = 0, []
for _ in range(3):
    x = (x + 0x9e3779b97f4a7c15) & M
    outs.append(mix(x))
if outs != [0xe220a8397b1dcdaf, 0x6e789e6aa1b965f4, 0x06c45d188009454f]:
    sys.exit("the model's mixer is not SplitMix64's")

def roll(seed, tick, who, why, n):
    h = 0x9e3779b97f4a7c15
    for word in (seed, tick & M, who, why):
        h = mix(h ^ word)
    return ((h >> 32) * n) >> 32

# A key: 11 bits of sx, 11 of sy, and 10 for the part, which is 0 for
# the scene and 1 + index for a tile; each simply cut to its bits.
def key(sx, sy, part):
    return ((sx & 0x7ff) << 21) | ((sy & 0x7ff) << 10) | (part & 0x3ff)

lines = keys = bad = 0
for line in open(sys.argv[1]):
    f = line.rstrip("\n").split("\t")
    if f[0] == "scene":
        keys += 1
        want = key(int(f[1]), int(f[2]), 0)
    elif f[0] == "tile":
        keys += 1
        want = key(int(f[1]), int(f[2]), 1 + int(f[3]))
    else:
        seed, tick, who, why, n = (int(v) for v in f[:5])
        lines += 1
        if not (len(f) == 6 and 0 <= seed < 2**32 and -2**63 <= tick < 2**63 and
                0 <= who < 2**32 and 0 <= why < 2**32 and 0 <= n < 2**32):
            sys.exit("line %d is not a name and an n" % lines)
        want = roll(seed, tick, who, why, n)
    if want != int(f[-1]):
        bad += 1
        if bad <= 4:
            sys.stderr.write("%s: the model says %d\n" % (line.rstrip("\n"), want))
sys.exit(1 if bad or lines < 40000 or keys < 6000 else 0)
PY
: > "$dir/roll_model.err"
if [ "$roll_built" -eq 1 ] && "$dir/roll" table > "$dir/roll.table" 2> /dev/null &&
    python3 "$dir/roll_model.py" "$dir/roll.table" 2> "$dir/roll_model.err"
then
    pass roll-model
else
    fail roll-model "hamlet_roll is not what its header says, by the model"
    sed -n '1,4p' "$dir/roll_model.err"
fi

# test/roll_world.c links the world to a hamlet_roll that writes each
# draw down before it asks the real one, and holds the world's draws
# from outside:
#   recompute  criterion 4: every logged spawn of seeds 1..20 over
#              2,000 ticks worked out again from the roll alone (gate,
#              faction, and the pick among the tiles then free); an
#              open gate with no spawn only on a full village; each
#              step of a lone wanderer
#   terrain    the village and the scenes east, north, north-east and
#              west of it, tile for tile, from the two terrain whys;
#              they differ; a scene let go and made again is the same
#   names      no name is drawn twice, but by a scene made again;
#              every draw is one of six kinds with its rule's n; every
#              tick draws its gate; a full plate draws no more
# The harness takes hamlet_roll.c in itself, under another name.
rw_modes="recompute terrain names"
rw_built=0
if [ -n "$roll_c" ] &&
    $hcc -I. -o "$dir/roll_world" test/roll_world.c hamlet_world.c hamlet_view.c $defs_c
then
    rw_built=1
    for m in $rw_modes; do
        if HAMLET_DEFS="$HAMLET_DEFS" "$dir/roll_world" "$m" \
            > "$dir/rw.out" 2> "$dir/rw.err" && [ ! -s "$dir/rw.out" ]
        then
            pass "roll-$m"
        else
            fail "roll-$m" "harness exit $?"
            sed -n '1,4p' "$dir/rw.err"
        fi
    done
else
    for m in $rw_modes; do
        fail "roll-$m" "harness did not compile"
    done
fi

# test/roll_static.c: the world draws through one function of its
# own, and a roll with no outcomes, which no rule can ask for, stops
# the world by name.
: > "$dir/rz.err"
if [ -n "$roll_c" ] &&
    $hcc -I. -o "$dir/roll_static" test/roll_static.c $roll_c $defs_c 2> "$dir/rz.err" &&
    HAMLET_DEFS="$HAMLET_DEFS" "$dir/roll_static" > "$dir/rz.out" 2> "$dir/rz.err" &&
    [ ! -s "$dir/rz.out" ]
then
    pass roll-zero
else
    fail roll-zero "a roll with no outcomes did not stop the world"
    sed -n '1,4p' "$dir/rz.err"
fi

# Criterion 3, independence. hamlet_world.c has one more draw in its
# wander path, thrown away, behind HAMLET_ROLL_TEST_EXTRA, which no
# build defines but this one. A world built with it makes those draws
# (the names law, linked to it, sees them and objects to their
# purpose), and its dumps for seeds 1..20 at 2,000 ticks are the plain
# world's, byte for byte: a draw moves no other draw. (With the old
# streams one more draw moved every later one.)
iok=1
idiff=0
if $hcc -DHAMLET_ROLL_TEST_EXTRA -I. -o "$dir/hamlet_extra" \
        $(sed -n 's/^SRC = //p' Makefile) -lm 2> "$dir/extra.err"
then
    for s in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do
        "$BIN" --seed "$s" --ticks 2000 < /dev/null > "$dir/ind.plain" 2> /dev/null
        "$dir/hamlet_extra" --seed "$s" --ticks 2000 < /dev/null \
            > "$dir/ind.extra" 2> /dev/null
        [ -s "$dir/ind.plain" ] && cmp -s "$dir/ind.plain" "$dir/ind.extra" ||
            idiff=$((idiff + 1))
    done
    [ "$idiff" -eq 0 ] || iok=0
else
    iok=0
    idiff="none could be made"
fi
# The extra draw is really made, or the law above would hold of a
# build that drew nothing more.
imade=no
if [ "$rw_built" -eq 1 ] &&
    $hcc -DHAMLET_ROLL_TEST_EXTRA -I. -o "$dir/roll_world_extra" \
        test/roll_world.c hamlet_world.c hamlet_view.c $defs_c 2>> "$dir/extra.err"
then
    HAMLET_DEFS="$HAMLET_DEFS" "$dir/roll_world_extra" names \
        > /dev/null 2> "$dir/extra.names"
    [ $? -eq 8 ] && imade=yes
fi
[ "$imade" = yes ] || iok=0
if [ "$iok" -eq 1 ]; then
    pass roll-independence
else
    fail roll-independence "one more draw moved the others: of 20 dumps, $idiff differ (the extra draw seen by the names law: $imade)"
    sed -n '1,4p' "$dir/extra.err"
fi

# The plate must fit the key: hamlet_world.c will not compile with
# more tiles than a key can name. With a copy of the header that says
# 33 by 31 (1,023 tiles, the most) it compiles; with 32 by 32, one
# tile more, it stops at the guard, by name.
plate() {
    rm -rf "$dir/plate"
    mkdir -p "$dir/plate" &&
        cp hamlet_world.c hamlet_roll.h hamlet_defs.h "$dir/plate/" 2> /dev/null &&
        sed "s/HAMLET_W = 11,/HAMLET_W = $1,/; s/HAMLET_H = 11,/HAMLET_H = $2,/" \
            hamlet_world.h > "$dir/plate/hamlet_world.h" &&
        grep -q "HAMLET_W = $1," "$dir/plate/hamlet_world.h" &&
        grep -q "HAMLET_H = $2," "$dir/plate/hamlet_world.h" || return 2
    cc -std=c99 -D_POSIX_C_SOURCE=200809L -c -I"$dir/plate" -o "$dir/plate/w.o" \
        "$dir/plate/hamlet_world.c" 2> "$dir/plate.err"
}
plate 33 31
p1=$?
plate 32 32
p2=$?
if [ "$p1" -eq 0 ] && [ "$p2" -ne 0 ] && [ "$p2" -ne 2 ] &&
    grep -q 'plate_fits_the_tile_key' "$dir/plate.err"
then
    pass roll-plate
else
    fail roll-plate "a plate too large for the tile key compiles, or the largest that fits does not"
fi
rm -rf "$dir/plate"

# Criterion 2, and design 5: the world has no generator left, and a
# scene no state of one. Nor is there anywhere else to keep one: a
# counter that outlived a call would be a generator by another name,
# however late it began to tell. So every object that outlives a call
# in hamlet_roll.c is a constant, and in hamlet_world.c a constant or
# one of three it has long had (its count of refusals, and two table
# lookups kept from init); and neither file shares data under a name
# of its own. The seeds of the display's cycles are not the world's
# draws and did not change (a non-goal): cycle 2 of base seed 1 and
# cycle 3 of base seed 7 have the seeds they always had.
# The one counter the world does keep, its refusals, is touched on
# the seven lines it always was: no rule reads it.
#   keeps FILE   the names of FILE's static objects that are not const
#   shares FILE  how many data symbols FILE's object gives other files
keeps() {
    grep -E '^[[:space:]]*static[[:space:]]' "$1" |
        grep -v -E '^static [^=;]*\(' | grep -v -E '^[[:space:]]*static const ' |
        sed -e 's/[[:space:]]*\/\*.*//' -e 's/[[:space:]]*=.*//' -e 's/;$//' \
            -e 's/.*[ *]//' | sort | tr '\n' ' '
}
shares() {
    cc -std=c99 -D_POSIX_C_SOURCE=200809L -O2 -c -o "$dir/state.o" "$1" 2> /dev/null &&
        nm "$dir/state.o" | awk 'NF == 3 && $2 ~ /^[BDCGSR]$/ { n++ } END { print n + 0 }'
}
if [ -s hamlet_world.c ] && ! grep -q 'splitmix32' hamlet_world.c &&
    ! grep -q -w 'rng' hamlet_world.c hamlet_world.h &&
    [ -s hamlet_roll.c ] && [ -z "$(keeps hamlet_roll.c)" ] &&
    [ -s hamlet_view.c ] && [ -z "$(keeps hamlet_view.c)" ] &&
    [ "$(keeps hamlet_world.c)" = "g_glyph_brush g_kind_folk g_refused " ] &&
    [ "$(grep -c 'g_refused' hamlet_world.c)" = 7 ] &&
    [ "$(shares hamlet_roll.c)" = 0 ] && [ "$(shares hamlet_world.c)" = 0 ] &&
    [ "$(shares hamlet_view.c)" = 0 ] &&
    [ "$("$BIN" --seed 1 --time 150 < /dev/null 2> /dev/null | tr '\n' ' ')" = \
        "base 1 cycle 2 seed 1614480030 tick 0 time 150.000 " ] &&
    [ "$("$BIN" --seed 7 --time 300 < /dev/null 2> /dev/null | tr '\n' ' ')" = \
        "base 7 cycle 3 seed 1285674393 tick 0 time 300.000 " ]
then
    pass roll-no-stream
else
    fail roll-no-stream "the world still has a generator, or somewhere to keep one"
fi

# ----------------------------------------------------------------------
# Request E1-01: the plate, a second world beside the old one. The
# checks below are its sheet; the old world's are above and do not
# change. Every harness of the plate is built with the build's flags
# and NDEBUG, as the Makefile builds athanor's chunk.c.
pcc="$hcc -DNDEBUG"
tables_c="hamlet_tables.c hamlet_defs.c hamlet_sha256.c vendor/athanor/chunk.c"
if [ ! -f hamlet_tables_embed.h ]; then
    python3 scripts/embed_defs.py defs hamlet_defs_embed.h hamlet_tables_embed.h
fi

# The ground is athanor's. Its two files are vendored unchanged: their
# sha256 is the one vendor/athanor/SOURCE.md records, and athanor's own
# tests, which are in chunk.c, still pass when hamlet builds them.
# (p and f are the sheet's two counts: no loop here may use the names.)
vok=1
for vf in chunk.c chunk.h; do
    have=$(sha256sum "vendor/athanor/$vf" 2> /dev/null | cut -d ' ' -f 1)
    [ -n "$have" ] && grep -q "^    $have  $vf " vendor/athanor/SOURCE.md || vok=0
done
if [ "$vok" -eq 1 ]; then
    pass athanor-vendored
else
    fail athanor-vendored "vendor/athanor is not what SOURCE.md records"
fi
if cc -std=c99 -O2 -DCHUNK_TEST -o "$dir/chunk_test" vendor/athanor/chunk.c -lm \
    2> /dev/null && "$dir/chunk_test" > "$dir/chunk_test.out" 2>&1 &&
    grep -q '^ok ' "$dir/chunk_test.out"
then
    pass athanor-chunk
else
    fail athanor-chunk "athanor's own chunk tests fail here"
fi

# The roll at a place. test/roll_at.c holds its laws, one a mode:
#   known   answers pinned from the model before the C was written
#   place   x, y and z each count, bit by bit, and none stands for
#           another
#   name    a name is part of the draw's name
#   dist    the outcomes of n = 7 come up evenly along each axis
# and the model works the table out again: hamlet_roll_at in another
# language, from the words of hamlet_roll.h alone, for the known
# answers and 20,000 more.
rat_modes="known place name dist"
if [ -n "$roll_c" ] && $hcc -I. -o "$dir/roll_at" test/roll_at.c $roll_c 2> /dev/null
then
    for m in $rat_modes; do
        if "$dir/roll_at" "$m" > "$dir/rat.out" 2> "$dir/rat.err" &&
            [ ! -s "$dir/rat.out" ]
        then
            pass "roll-at-$m"
        else
            fail "roll-at-$m" "harness exit $?"
            sed -n '1,4p' "$dir/rat.err"
        fi
    done
    cat > "$dir/roll_at_model.py" <<'PY'
import sys
M = (1 << 64) - 1

def mix(z):
    z = ((z ^ (z >> 30)) * 0xbf58476d1ce4e5b9) & M
    z = ((z ^ (z >> 27)) * 0x94d049bb133111eb) & M
    return z ^ (z >> 31)

def roll_at(seed, tick, x, y, z, why, name, n):
    h = 0x9e3779b97f4a7c15
    for w in (seed, tick & M, x & M, y & M, z & M, why):
        h = mix(h ^ w)
    if name is not None:
        for b in name.encode():
            h = mix(h ^ b)
        h = mix(h ^ 0x100)
    return ((h >> 32) * n) >> 32

lines = bad = 0
for line in sys.stdin:
    f = line.split()
    name = None if f[6] == '-' else ('' if f[6] == '=' else f[6])
    lines += 1
    if roll_at(int(f[0]), int(f[1]), int(f[2]), int(f[3]), int(f[4]),
               int(f[5]), name, int(f[7])) != int(f[8]):
        bad += 1
print(lines, bad)
PY
    if [ "$("$dir/roll_at" table | python3 "$dir/roll_at_model.py")" = "20011 0" ]
    then
        pass roll-at-model
    else
        fail roll-at-model "the C and the model disagree"
    fi
else
    for m in $rat_modes model; do
        fail "roll-at-$m" "harness did not compile"
    done
fi

# The plate's six tables. test/tables.c holds their laws:
#   load      they load, and what follows from them is as worked by
#             hand (a tree is eight logs; a log is 240,000 units)
#   calendar  TIME-23: 360 days after any date, the day and the month
#             are the same and the year is one more; a day is 5,760
#             ticks; a tick turned into a date and back is the tick
#   refuse    a copy with one fault is refused by the fault's name:
#             68 faults, a missing file, an unknown field, a duplicate,
#             a value out of range, a name another table lacks, and
#             one table against another; then the good copy loads
#   old       the same for nine faults in materials and kinds, whose
#             new fields are asked for only when the plate's tables
#             load: a process each, named if it fails
#   seven     a folder with the old seven alone still serves the old
#             world, and the plate's load is refused by name
if $pcc -I. -o "$dir/tables" test/tables.c $tables_c -lm 2> "$dir/tables.cc"
then
    for m in load calendar; do
        if "$dir/tables" "$m" 2> "$dir/tables.err"; then
            pass "tables-$m"
        else
            fail "tables-$m" "$(sed -n '1p' "$dir/tables.err")"
        fi
    done
    for m in refuse seven; do
        rm -rf "$dir/tables_tmp"
        if HAMLET_TEST_SRC="$(pwd)/defs" HAMLET_TEST_TMP="$dir/tables_tmp" \
            "$dir/tables" "$m" 2> "$dir/tables.err"
        then
            pass "tables-$m"
        else
            fail "tables-$m" "$(sed -n '1,3p' "$dir/tables.err")"
        fi
    done
    told=
    for c in $("$dir/tables" old list); do
        rm -rf "$dir/tables_tmp"
        HAMLET_TEST_SRC="$(pwd)/defs" HAMLET_TEST_TMP="$dir/tables_tmp" \
            "$dir/tables" old "$c" 2> "$dir/tables.err" || told="$told $c"
    done
    if [ -z "$told" ] && [ "$("$dir/tables" old list | wc -l)" -eq 9 ]; then
        pass tables-refuse-old
    else
        fail tables-refuse-old "not refused by name:$told"
    fi

    # Each table's schema is the .fields file beside it (BOOK-5): the
    # keys the loader takes are the fields it names, in its order.
    for t in world time forms nodes verbs editions marks; do
        sed -e '/^#/d' -e '/^[a-z]*: /d' -e '/^$/d' "defs/$t.fields" |
            awk -v t="$t" '{ print t, $1 }'
    done > "$dir/fields.txt"
    if "$dir/tables" schema > "$dir/schema.txt" &&
        [ -s "$dir/fields.txt" ] && cmp -s "$dir/fields.txt" "$dir/schema.txt"
    then
        pass tables-fields
    else
        fail tables-fields "a .fields file and the loader disagree"
        diff "$dir/fields.txt" "$dir/schema.txt" | sed -n '1,6p'
    fi

    # The tables baked into the binary are the folder's, and what the
    # plate reads of them does not change with a comment or a space.
    mkdir -p "$dir/tables_plain"
    for tf in defs/*.txt; do
        sed -e '/^#/d' -e 's/  */ /g' "$tf" > "$dir/tables_plain/$(basename "$tf")"
    done
    "$dir/tables" text > "$dir/tables.dir"
    ( cd "$dir" && env -u HAMLET_DEFS ./tables text ) > "$dir/tables.embed"
    HAMLET_DEFS="$dir/tables_plain" "$dir/tables" text > "$dir/tables.plain"
    if [ -s "$dir/tables.dir" ] && cmp -s "$dir/tables.dir" "$dir/tables.embed" &&
        cmp -s "$dir/tables.dir" "$dir/tables.plain" &&
        [ "$(tail -n 1 "$dir/tables.dir" | wc -c)" -eq 65 ]
    then
        pass tables-text
    else
        fail tables-text "the baked tables, or a copy without comments, read otherwise"
    fi

    # The marks (request E1-01a): how a view draws each sort of thing
    # on the plate, as data. They load after the six and are the ones
    # written; a copy with one fault is refused by the fault's name
    # (51 faults: a mark nothing draws, two marks of one thing, a
    # thing with no mark, a size, a least, a depth or a fill that is
    # none), and a folder without them still loads the six. And they
    # are no part of the tables' text, so no state depends on how it
    # is drawn: with the marks loaded, with another colour in them,
    # and with none, the text and its sha256 are the same (mutant:
    # write the marks into the text).
    if "$dir/tables" marks 2> "$dir/tables.err"; then
        pass marks-load
    else
        fail marks-load "$(sed -n '1p' "$dir/tables.err")"
    fi
    rm -rf "$dir/tables_tmp"
    if HAMLET_TEST_SRC="$(pwd)/defs" HAMLET_TEST_TMP="$dir/tables_tmp" \
        "$dir/tables" marks-refuse > "$dir/marks.out" 2> "$dir/tables.err" &&
        [ "$(cat "$dir/marks.out")" = "faults 51" ]
    then
        pass marks-refuse
    else
        fail marks-refuse "$(sed -n '1,3p' "$dir/tables.err")"
    fi
    rm -rf "$dir/tables_recol" "$dir/tables_bare"
    cp -r defs "$dir/tables_recol"
    cp -r defs "$dir/tables_bare"
    sed 's/^fill        2E6E32$/fill        FF00FF/' defs/marks.txt \
        > "$dir/tables_recol/marks.txt"
    rm -f "$dir/tables_bare/marks.txt"
    "$dir/tables" text-marked > "$dir/tables.marked" 2> /dev/null
    HAMLET_DEFS="$dir/tables_recol" "$dir/tables" text-marked \
        > "$dir/tables.recol" 2> /dev/null
    HAMLET_DEFS="$dir/tables_bare" "$dir/tables" text > "$dir/tables.bare" 2> /dev/null
    if [ -s "$dir/tables.dir" ] && cmp -s "$dir/tables.dir" "$dir/tables.marked" &&
        cmp -s "$dir/tables.dir" "$dir/tables.recol" &&
        cmp -s "$dir/tables.dir" "$dir/tables.bare" &&
        ! cmp -s defs/marks.txt "$dir/tables_recol/marks.txt" &&
        ! HAMLET_DEFS="$dir/tables_bare" "$dir/tables" text-marked \
            > /dev/null 2>&1
    then
        pass marks-outside
    else
        fail marks-outside "the tables' text moves with the marks"
    fi
else
    for m in load calendar refuse seven refuse-old fields text; do
        fail "tables-$m" "harness did not compile"
    done
    for m in load refuse outside; do
        fail "marks-$m" "harness did not compile"
    done
    sed -n '1,6p' "$dir/tables.cc"
fi


# The plate itself (request E1-01, design C to H; its criteria 4 to
# 19). Its laws are held by harnesses of their own:
#   test/path.c         reach and routes, against a plain search
#   test/ground.c       the ground in athanor's box
#   test/plate.c        the laws over whole runs of seeds
#   test/plate_board.c  the laws on boards laid by hand (test/board.h)
# and tools/plate_check.h is the second opinion they and the batch
# runner share: the ledger, a plainer search for work, the detectors.
#
# How far the spans are thinned. The request asks for seeds 1 to 100
# over two days with the state hashed at every tick. Here seeds 1 to
# 4 are hashed at every tick and seeds 5 to 100 at every 32nd and at
# the end; every other law is held at every tick of all hundred. The
# watched run maps the whole box at every tick for seeds 1 and 2 and
# at every 16th for seeds 3 to 10, and looks at every creature's tile
# at every tick for all ten. Under make sanitize, where a tick costs
# several times as much: seeds 1 and 2 at every tick and 3 to 24 at
# every 32nd; the watched run seeds 1 to 3, mapped at every 16th
# tick; the ground's tiles for 12 seeds and founding for 150.
plate_c="hamlet_plate.c hamlet_plate_tick.c hamlet_plate_text.c hamlet_plate_matter.c hamlet_matter.c hamlet_fell.c hamlet_hinge.c hamlet_skill.c hamlet_plate_work.c hamlet_ground.c hamlet_path.c $tables_c $roll_c"
pl_parts="1:4:1 5:36:32 37:68:32 69:100:32"
pl_seeds=100
pl_watch="1:2:16:1 3:10:32:16"
pl_ground=100
pl_found=1000
case $BIN in
    *sanitize*)
        pl_parts="1:2:1 3:13:32 14:24:32"
        pl_seeds=24
        pl_watch="1:3:32:16"
        pl_ground=12
        pl_found=150
        ;;
esac
# The value of one line of a harness's counts, summed over files.
pl_sum() {
    pl_key=$1
    shift
    awk -v k="$pl_key" '$1 == k { n += $2; seen = 1 }
        END { if (seen) print n; else print "none" }' "$@" 2> /dev/null
}

# Reach and routes (design E.2, E.4, E.5): the step rule on grids
# written out by hand (mutant: cut a corner); a step can be taken back;
# every distance is a plain search's and every way adds up; reach
# agrees with routes; the nearest wanted column is the nearest, with
# and without a place to head for; and one search serves them all.
if $hcc -I. -o "$dir/path" test/path.c hamlet_path.c 2> "$dir/path.cc" &&
    "$dir/path" 400 > "$dir/path.out" 2> "$dir/path.err" &&
    grep -q -E '^path: 400 grids and [0-9]+ nearest searches agree with a plain search$' "$dir/path.out"
then
    pass path-laws
else
    fail path-laws "$(sed -n '1p' "$dir/path.out" "$dir/path.err" "$dir/path.cc" 2> /dev/null | sed -n '1p')"
fi

# Criterion 4, the ground. Every tile of the box is 64 cells of one
# kind in athanor's chunks, and that kind is the land rule's (mutant:
# shape the land a cell at a time). No two columns that share a face
# differ by more than a tile. The box made forwards and made backwards
# has the same checksums. And a board's ground is flat, dry dirt.
if $pcc -I. -o "$dir/ground" test/ground.c hamlet_ground.c $tables_c $roll_c -lm \
    2> "$dir/ground.cc"
then
    "$dir/ground" tiles 1 "$pl_ground" > "$dir/gt.out" 2> "$dir/gt.err"
    if [ "$(pl_sum breaks "$dir/gt.out")" = 0 ] &&
        [ "$(pl_sum tiles "$dir/gt.out")" = $((pl_ground * 128 * 128 * 32)) ] &&
        [ "$(pl_sum dense "$dir/gt.out")" -gt 0 ]
    then
        pass ground-tiles
    else
        fail ground-tiles "a tile is not 64 cells of the land rule's kind: $(tr '\n' ' ' < "$dir/gt.out")"
    fi
    "$dir/ground" banks 1 100 > "$dir/gb.out" 2> "$dir/gb.err"
    if [ "$(pl_sum breaks "$dir/gb.out")" = 0 ] &&
        [ "$(pl_sum columns "$dir/gb.out")" = $((100 * 144 * 144)) ]
    then
        pass ground-banks
    else
        fail ground-banks "$(tr '\n' ' ' < "$dir/gb.out")"
    fi
    gok=1
    for gs in 1 7; do
        [ "$("$dir/ground" order "$gs" 2> /dev/null | tr '\n' ' ')" = "chunks 1024 breaks 0 " ] || gok=0
    done
    if [ "$gok" -eq 1 ]; then
        pass ground-order
    else
        fail ground-order "the box made backwards is not the box made forwards"
    fi
    if [ "$("$dir/ground" flat 2> /dev/null | tr '\n' ' ')" = "tiles 880 breaks 0 " ]; then
        pass ground-flat
    else
        fail ground-flat "a board's ground is not flat, dry dirt over stone"
    fi
else
    for m in tiles banks order flat; do
        fail "ground-$m" "harness did not compile"
    done
    sed -n '1,6p' "$dir/ground.cc"
fi

# Copies of the tables for the laws that are held under other tables:
#   quick   a bush bears a day after it is first taken from, and the
#           node that is felled comes back in one to three days and
#           grows in eight: bearing, sprouting and growing all fall
#           within a few days' run
#   more    one more kind of node, first in the table's order
#   named   every node, form, material and kind renamed
pl_defs=$(pwd)/defs
pl_tmp=$(CDPATH= cd -- "$dir" && pwd)
rm -rf "$pl_tmp/quick" "$pl_tmp/more" "$pl_tmp/named"
cp -r defs "$pl_tmp/quick"
cp -r defs "$pl_tmp/more"
sed -e '/^node  *bush/,/^$/ s/^bears .*/bears       1/' \
    -e '/^node  *tree/,$ s/^grow .*/grow        8/' \
    -e '/^node  *tree/,$ s/^wild .*/wild        spacing 2  share 600  wait 2/' \
    defs/nodes.txt > "$pl_tmp/quick/nodes.txt"
awk '/^node  *boulder/ && !done {
        print "node        aspen"
        print "material    wood"
        print "amount      250000"
        print "piece       log"
        print "work        60"
        print "form        tree"
        print "grow        3600"
        print "ground      dirt"
        print "wild        spacing 2  share 600  wait 90"
        print "bears       -"
        print "glyph       A a"
        print ""
        done = 1
    }
    { print }' defs/nodes.txt > "$pl_tmp/more/nodes.txt"
cat > "$dir/rename.py" <<'PY'
import os, sys

src, dst = sys.argv[1], sys.argv[2]
os.makedirs(dst, exist_ok=True)

def names(table, word):
    out = set()
    for line in open(os.path.join(src, table)):
        t = line.split()
        if len(t) >= 2 and t[0] == word:
            out.add(t[1])
    return out

held = (names('materials.txt', 'material') | names('kinds.txt', 'kind') |
        names('forms.txt', 'form') | names('nodes.txt', 'node'))

def new(tok):
    return 'x' + tok if tok in held else tok

# The keys whose values name a record, and which of the values do.
ALL = None
refs = {
    'materials.txt': {'material': [0]},
    'kinds.txt': {'kind': [0], 'parent': [0], 'material': [0]},
    'tiles.txt': {'material': [0]},
    'forms.txt': {'form': [0], 'matter': [1]},
    'nodes.txt': {'node': [0], 'material': [0], 'piece': [0], 'form': [0],
                  'ground': ALL},
    'editions.txt': {'kind': [0]},
    'marks.txt': {'of': [1]},
}
for name in sorted(os.listdir(src)):
    path = os.path.join(src, name)
    if not name.endswith('.txt'):
        open(os.path.join(dst, name), 'wb').write(open(path, 'rb').read())
        continue
    out = []
    kinds_record = False
    for line in open(path):
        t = line.split()
        if not t or t[0].startswith('#'):
            out.append(line)
            if not t:
                kinds_record = False
            continue
        if name == 'world.txt':
            # The record "kinds" maps athanor's names, which stay, to
            # materials, which do not.
            if t[0] == 'world':
                kinds_record = t[1] == 'kinds'
            elif kinds_record:
                t[1] = new(t[1])
        else:
            which = refs.get(name, {}).get(t[0], [])
            if which is ALL:
                which = range(len(t) - 1)
            for i in which:
                if i + 1 < len(t):
                    t[i + 1] = new(t[i + 1])
        out.append(t[0].ljust(11) + ' ' + '  '.join(t[1:]) + '\n')
    open(os.path.join(dst, name), 'w').write(''.join(out))
print(' '.join(sorted(held)))
PY
pl_names=$(python3 "$dir/rename.py" defs "$pl_tmp/named" 2> /dev/null)

pl_built=0
if $pcc -I. -o "$dir/plate" test/plate.c $plate_c -lm 2> "$dir/plate.cc" &&
    $pcc -I. -o "$dir/plate_board" test/plate_board.c $plate_c -lm 2>> "$dir/plate.cc"
then
    pl_built=1
fi
if [ "$pl_built" -eq 1 ]; then
    # The long runs go first, in the background, and are read below.
    pl_n=0
    for part in $pl_parts; do
        pl_n=$((pl_n + 1))
        ( IFS=:; set -- $part
          "$dir/plate" laws "$1" "$2" 2 "$3" > "$dir/laws.$pl_n.out" 2> "$dir/laws.$pl_n.err"
          echo $? > "$dir/laws.$pl_n.rc" ) &
    done
    "$dir/plate" found 1 "$pl_found" > "$dir/found.out" 2> "$dir/found.err" &

    # Criterion 5, sites. No two sites of one kind are nearer than its
    # spacing, and what holds a column is the first kind, in the
    # table's order, whose site it is and whose ground it suits. With
    # one more kind in the tables every other kind's sites are where
    # they were (mutant: name a kind's draw by its place in the table).
    "$dir/plate" sites 1 100 > "$dir/sites.out" 2> "$dir/sites.err"
    if [ "$(pl_sum near "$dir/sites.out")" = 0 ] &&
        [ "$(pl_sum claims "$dir/sites.out")" = 0 ] &&
        [ "$(pl_sum sites "$dir/sites.out")" -gt 30000 ]
    then
        pass plate-sites
    else
        fail plate-sites "$(tr '\n' ' ' < "$dir/sites.out")"
    fi
    sok=1
    for ss in 1 2 3; do
        "$dir/plate" sites-dump "$ss" boulder bush tree > "$dir/sd.plain" 2> /dev/null || sok=0
        HAMLET_DEFS="$pl_tmp/more" "$dir/plate" sites-dump "$ss" boulder bush tree \
            > "$dir/sd.more" 2> /dev/null || sok=0
        HAMLET_DEFS="$pl_tmp/more" "$dir/plate" sites-dump "$ss" aspen \
            > "$dir/sd.aspen" 2> /dev/null || sok=0
        [ "$(wc -l < "$dir/sd.plain")" -gt 100 ] && [ -s "$dir/sd.aspen" ] &&
            cmp -s "$dir/sd.plain" "$dir/sd.more" || sok=0
    done
    if [ "$sok" -eq 1 ]; then
        pass plate-sites-new-kind
    else
        fail plate-sites-new-kind "one more kind of node moved another kind's sites"
    fi

    # Criterion 17: the scenario. One founder, one node of two pieces,
    # one stockpile tile; the lines below were worked out by hand from
    # the tables before the plate was built (the request's Scenario),
    # and are the tick, the verb, who, the job, the node, the form,
    # the count, the ml, the owner and the tile of each event. The
    # node comes up again on a day the seed sets, from 45 to 135 days
    # after it was felled.
    SCENARIO="0 job 1 fell - - 0 0 0 6 2 1
488 fell 1 - 6,2,1 trunk 1 125000 0 6 2 1
488 spent 1 - 6,2,1 - 0 0 0 6 2 1
489 job 1 chop - - 0 0 0 7 2 1
503 chop 1 - - log 1 62500 0 7 2 1
504 job 1 haul - - 0 0 0 7 2 1
507 lift 1 - - log 1 62500 0 7 2 1
526 put 1 - - log 1 62500 1 0 2 1
527 idle 1 - - - 0 0 0 1 2 1"
    "$dir/plate" scenario > "$dir/scen.out" 2> "$dir/scen.err"
    scrc=$?
    scgot=$(awk -F '\t' 'NR > 1 && $4 != "sprout" { print $2, $4, $5, $6, $7, $9, $11, $12, $13, $14, $15, $16 }' "$dir/scen.out")
    scday=$(awk -F '\t' '$4 == "sprout" && $7 == "6,2,1" && $2 % 5760 == 0 { print $2 / 5760 }' "$dir/scen.out")
    if [ "$scrc" -eq 0 ] && [ "$scgot" = "$SCENARIO" ] &&
        [ "$(wc -l < "$dir/scen.out")" -eq 11 ] && [ -n "$scday" ] &&
        [ "$scday" -ge 45 ] && [ "$scday" -le 135 ] &&
        [ "$(sed -n '2p' "$dir/scen.out" | cut -f 3)" = "1-01-01 00:00:00" ] &&
        [ "$(sed -n '3p' "$dir/scen.out" | cut -f 3)" = "1-01-01 02:02:00" ] &&
        [ "$(sed -n '10p' "$dir/scen.out" | cut -f 3)" = "1-01-01 02:11:45" ]
    then
        pass plate-scenario
    else
        fail plate-scenario "the scenario's events are not the request's: $(sed -n '1p' "$dir/scen.err")"
        echo "$scgot" | sed -n '1,14p'
    fi
    # Criterion 19: the scenario's events, every byte, sprout and all.
    pl_gold=test/gold/plate-scenario.events.sha256
    if [ -f "$pl_gold" ] &&
        [ "$(sha256sum < "$dir/scen.out" | awk '{ print $1 }')" = "$(tr -d ' \t\r\n' < "$pl_gold")" ]
    then
        pass plate-scenario-gold
    else
        fail plate-scenario-gold "the scenario's events are not the gold's"
    fi
    # The scenario's map: what a tile shows is the first of a
    # creature, a lying thing, a node, an empty stockpile tile and
    # the ground.
    MAPS="........
........
_.@...T.
........
........

........
........
_....@T.
........
........

........
........
_....@T.
........
........

........
........
=@......
........
........"
    if [ "$("$dir/plate_board" map 2> /dev/null)" = "$MAPS" ]; then
        pass plate-map
    else
        fail plate-map "the scenario's map is not as drawn by hand"
    fi

    # The laws on boards (test/plate_board.c says what each lays):
    #   work   criterion 9 (mutant: bank work at every tick)
    #   room   criterion 12 (mutant: let a body into a tile whatever is
    #          in it)
    #   mass   criterion 13
    #   walk   design E.4
    #   claim  design G.4
    #   drop   design G.5 (mutant: keep a reservation after its job is
    #          dropped)
    for m in work room mass walk claim drop; do
        if "$dir/plate_board" "$m" > "$dir/pb.out" 2> "$dir/pb.err" &&
            grep -q "^$m: " "$dir/pb.out" && [ "$(wc -l < "$dir/pb.out")" -eq 1 ]
        then
            pass "plate-$m"
        else
            fail "plate-$m" "$(sed -n '1p' "$dir/pb.err")"
        fi
    done

    # Criterion 6, wild growth. A felled node's site comes up on the
    # day the seed sets and holds what its age gives, whether the
    # worker stays by it or is carried far off (mutant: draw the wait
    # from the tick the site opened and not from its day); and a plate
    # nobody touches is, after a year, the plate of its first day.
    # Both under the tables as they are and under quick ones.
    wok=1
    : > "$dir/wild.err"
    for wd in "$pl_defs" "$pl_tmp/quick"; do
        HAMLET_DEFS="$wd" "$dir/plate_board" wild > "$dir/wild.out" 2>> "$dir/wild.err" &&
            grep -q '^wild: felled day 0, up day [0-9]*, [0-9]* ml after a year, whoever is near$' "$dir/wild.out" || wok=0
        [ "$(HAMLET_DEFS="$wd" "$dir/plate" untouched 1 360 2>> "$dir/wild.err" | sed -n '1p')" = "untouched 0" ] || wok=0
    done
    if [ "$wok" -eq 1 ]; then
        pass plate-wild
    else
        fail plate-wild "$(sed -n '1p' "$dir/wild.err")"
    fi

    # Criterion 14 on tables in which matter comes into the plate
    # within the span: eight days of three seeds under the quick
    # tables, with every law of the long runs held, and nodes that
    # sprouted, grew and bore to hold them to.
    HAMLET_DEFS="$pl_tmp/quick" "$dir/plate" laws 1 3 8 64 > "$dir/quick.out" 2> "$dir/quick.err"
    qok=1
    for k in sound books taking room missed stuck replay wheel; do
        [ "$(pl_sum "$k" "$dir/quick.out")" = 0 ] || qok=0
    done
    for k in sprouts grows bears spents; do
        [ "$(pl_sum "$k" "$dir/quick.out")" != none ] &&
            [ "$(pl_sum "$k" "$dir/quick.out")" -gt 0 ] || qok=0
    done
    if [ "$qok" -eq 1 ]; then
        pass plate-books-growing
    else
        fail plate-books-growing "$(tr '\n' ' ' < "$dir/quick.out") $(sed -n '1p' "$dir/quick.err")"
    fi

    # Criterion 18: no rule names a record. Under a copy of the tables
    # with every node, form, material and kind renamed, the scenario
    # gives the same events up to the founder's first wait, names
    # aside, and a day of two seeds keeps every law. (The day a node
    # comes up, and where the seed's nodes stand, are draws named by a
    # kind's name, so that a new row moves no other kind's: under
    # other names they are other draws, by design C.5.) And no source
    # of the plate holds the name of a record of those four tables.
    nok=1
    "$dir/plate" scenario bare > "$dir/bare.plain" 2> /dev/null || nok=0
    HAMLET_DEFS="$pl_tmp/named" "$dir/plate" scenario bare > "$dir/bare.named" 2> /dev/null || nok=0
    # Official scenario bare is 9 lines up to the first wait: job
    # fell, fell, spent, job chop, chop (one trunk unit), job haul,
    # lift, put, idle. H3 was 10 (two log-sized pieces, two hauls).
    [ "$(wc -l < "$dir/bare.plain")" -eq 9 ] && cmp -s "$dir/bare.plain" "$dir/bare.named" || nok=0
    HAMLET_DEFS="$pl_tmp/named" "$dir/plate" scenario 2> /dev/null | grep -q 'xlog.xwood' || nok=0
    HAMLET_DEFS="$pl_tmp/named" "$dir/plate" laws 1 2 1 64 > "$dir/named.out" 2> /dev/null || nok=0
    for k in sound books taking room missed stuck replay wheel; do
        [ "$(pl_sum "$k" "$dir/named.out")" = 0 ] || nok=0
    done
    [ "$(pl_sum takes "$dir/named.out")" != none ] && [ "$(pl_sum takes "$dir/named.out")" -gt 0 ] || nok=0
    : > "$dir/named.hits"
    [ "$(echo "$pl_names" | wc -w)" -ge 20 ] || nok=0
    for nm in $pl_names; do
        grep -n "\"$nm\"" hamlet_ground.c hamlet_ground.h hamlet_path.c hamlet_path.h \
            hamlet_plate.c hamlet_plate.h hamlet_plate_in.h hamlet_plate_matter.c hamlet_matter.c hamlet_matter.h hamlet_fell.c hamlet_fell.h hamlet_hinge.c hamlet_skill.c hamlet_plate_work.c hamlet_hinge.h hamlet_skill.h hamlet_plate_tick.c \
            hamlet_plate_text.c hamlet_plate_cli.c hamlet_plate_cli.h hamlet_tables.c \
            hamlet_tables.h tools/batch_plate.c tools/plate_check.h >> "$dir/named.hits"
    done
    [ ! -s "$dir/named.hits" ] || nok=0
    if [ "$nok" -eq 1 ]; then
        pass plate-names
    else
        fail plate-names "a rule of the plate knows a record by its name"
        sed -n '1,4p' "$dir/named.hits"
    fi

    # Criterion 15: watching changes nothing. A run in which the box
    # is mapped and every creature's tile looked at through athanor's
    # box has the state hashes of the silent run, and looking did
    # make chunks (mutant: put the count of chunks made into the
    # state).
    wok=1
    for part in $pl_watch; do
        ( IFS=:; set -- $part
          "$dir/plate" watch "$1" "$2" 2 "$3" "$4" ) > "$dir/watch.out" 2> "$dir/watch.err" || wok=0
        [ "$(tr '\n' ' ' < "$dir/watch.out" | sed 's/maps [0-9]* looks [0-9]* //')" = "watch 0 chunks made " ] || wok=0
    done
    if [ "$wok" -eq 1 ]; then
        pass plate-watching
    else
        fail plate-watching "a watched run is not the silent run: $(tr '\n' ' ' < "$dir/watch.out")"
    fi

    # The long runs: seeds 1 to 100 for two days (thinned as said at
    # the head of this block). A line a law:
    #   one-place    criterion 11: the plate counted over after every
    #                tick; no thing in two places or in none, no
    #                reservation without its job, nothing overdue
    #   books        criterion 14: the ledger (mutant: make a second
    #                piece at a stroke)
    #   taking       criterion 10: each node an event names holds what
    #                the events say
    #   room-held    criterion 12: no tile a creature is in holds more
    #                than its room
    #   nobody-stuck criterion 16: no choice to wait while a plainer
    #                search found a job, and nobody a detector caught
    #                with a job open
    #   replays      criterion 7: a second run has the same hashes
    #   wheel        criterion 8: so has a run that asks everyone at
    #                every tick (mutant: file a creature a tick late)
    wait
    pl_n=0
    pl_files=
    lok=1
    for part in $pl_parts; do
        pl_n=$((pl_n + 1))
        [ "$(cat "$dir/laws.$pl_n.rc" 2> /dev/null)" = 0 ] || lok=0
        pl_files="$pl_files $dir/laws.$pl_n.out"
    done
    [ "$(pl_sum seeds $pl_files)" = "$pl_seeds" ] || lok=0
    [ "$(pl_sum ticks $pl_files)" = $((pl_seeds * 11520)) ] || lok=0
    [ "$(pl_sum takes $pl_files)" != none ] && [ "$(pl_sum takes $pl_files)" -gt $((pl_seeds * 100)) ] || lok=0
    if [ "$lok" -ne 1 ]; then
        echo "plate: the long runs did not run: $(sed -n '1p' "$dir"/laws.*.err | sed -n '1p')"
    fi
    for pair in one-place:sound books:books taking:taking room-held:room \
        replays:replay wheel:wheel; do
        if [ "$lok" -eq 1 ] && [ "$(pl_sum "${pair#*:}" $pl_files)" = 0 ]; then
            pass "plate-${pair%%:*}"
        else
            fail "plate-${pair%%:*}" "${pair#*:} $(pl_sum "${pair#*:}" $pl_files) over seeds 1..$pl_seeds"
        fi
    done
    if [ "$lok" -eq 1 ] && [ "$(pl_sum missed $pl_files)" = 0 ] &&
        [ "$(pl_sum stuck $pl_files)" = 0 ]
    then
        pass plate-nobody-stuck
    else
        fail plate-nobody-stuck "missed $(pl_sum missed $pl_files), stuck $(pl_sum stuck $pl_files) over seeds 1..$pl_seeds"
    fi
    # Founding (design G.1) is refused for no seed, and is each time
    # the spot, the strip and the founders a plain search gives.
    if [ "$(tr '\n' ' ' < "$dir/found.out")" = "refused 0 found 0 " ]; then
        pass plate-founding
    else
        fail plate-founding "seeds 1..$pl_found: $(tr '\n' ' ' < "$dir/found.out") $(sed -n '1p' "$dir/found.err")"
    fi
else
    for m in sites sites-new-kind scenario scenario-gold map work room mass walk claim \
        drop wild books-growing names watching one-place books taking room-held \
        replays wheel nobody-stuck founding; do
        fail "plate-$m" "harness did not compile"
    done
    sed -n '1,8p' "$dir/plate.cc"
fi

# The command's fifth form (design H.5). Its dump is the same bytes
# for the same seed and span, from the tables in defs/ or from those
# baked into the binary, and it reads no stdin.
plok=1
"$BIN" --plate --seed 1 --ticks 0 < /dev/null > "$dir/pl0.out" 2> "$dir/pl0.err" || plok=0
[ ! -s "$dir/pl0.err" ] || plok=0
[ "$(sed -n '1,5p' "$dir/pl0.out" | tr '\n' ' ')" = "plate seed 1 edition e1 tick 0 date 1-01-01 00:00:00 " ] || plok=0
[ "$(sed -n '8p' "$dir/pl0.out")" = "creatures 7" ] || plok=0
[ "$(sed -n '9,15p' "$dir/pl0.out" | awk '$2 == "folk" && $6 == "-" && $7 == "none" && $8 == "-"' | wc -l)" -eq 7 ] || plok=0
[ "$(sed -n '16,$p' "$dir/pl0.out" | tr '\n' ' ')" = "things bunch stockpile 0 outside 0 held 0 copper stockpile 0 outside 0 held 0 dirt stockpile 0 outside 0 held 0 fish stockpile 0 outside 0 held 0 iron stockpile 0 outside 0 held 0 log stockpile 0 outside 0 held 0 root stockpile 0 outside 0 held 0 sand stockpile 0 outside 0 held 0 stone stockpile 0 outside 0 held 0 stump stockpile 0 outside 0 held 0 tin stockpile 0 outside 0 held 0 trunk stockpile 0 outside 0 held 0 nodes spent 0 sprouted 0 " ] || plok=0
"$BIN" --plate --seed 1 --days 1 --hash < /dev/null > "$dir/pl1.out" 2> /dev/null || plok=0
"$BIN" --plate --seed 1 --ticks 5760 --hash < /dev/null > "$dir/pl2.out" 2> /dev/null || plok=0
cmp -s "$dir/pl1.out" "$dir/pl2.out" || plok=0
[ "$(sed -n '4,5p' "$dir/pl1.out" | tr '\n' ' ')" = "tick 5760 date 1-01-02 00:00:00 " ] || plok=0
( cd "$dir/emptycwd" && env -u HAMLET_DEFS "$absbin" --plate --seed 1 --days 1 --hash \
    < /dev/null > "$absdir/pl3.out" 2> /dev/null ) || plok=0
cmp -s "$dir/pl1.out" "$dir/pl3.out" || plok=0
printf 'create\nlook\n' > "$dir/pl.in"
( "$BIN" --plate --ticks 3 > /dev/null 2>&1; cat ) < "$dir/pl.in" > "$dir/pl.left"
cmp -s "$dir/pl.left" "$dir/pl.in" || plok=0
if [ "$plok" -eq 1 ]; then
    pass plate-cli
else
    fail plate-cli "the plate's dump is not as laid down, or not the same twice"
    sed -n '1,3p' "$dir/pl0.err"
fi

# Criterion 19: the state of seed 1 at the end of day 2, and its map
# at tick 0, whole box. The hash the command prints is the sha256 of
# the state as text, which no other check pins.
pl_gold=test/gold/plate-seed1-day2.state.sha256
got=$("$BIN" --plate --seed 1 --days 2 --hash < /dev/null 2> /dev/null | sed -n 's/^hash //p')
if [ -f "$pl_gold" ] && [ -n "$got" ] && [ "$got" = "$(tr -d ' \t\r\n' < "$pl_gold")" ]; then
    pass plate-gold-state
else
    fail plate-gold-state "sha256 $got is not the gold's"
fi
pl_gold=test/gold/plate-seed1.map.sha256
"$BIN" --plate --seed 1 --ticks 0 --map 128,128 < /dev/null 2> /dev/null |
    sed '1,/^map 128 128$/d' > "$dir/pl.map"
got=$(sha256sum < "$dir/pl.map" | awk '{ print $1 }')
if [ -f "$pl_gold" ] && [ "$(wc -l < "$dir/pl.map")" -eq 128 ] &&
    [ "$got" = "$(tr -d ' \t\r\n' < "$pl_gold")" ]
then
    pass plate-gold-map
else
    fail plate-gold-map "sha256 $got is not the gold's"
fi

# The table of --events: a header, then every event of the run in
# order, numbered from 0 with none left out; and the map of --map is
# as many rows and columns as were asked for.
"$BIN" --plate --seed 3 --ticks 2000 --events --map 31,9 < /dev/null > "$dir/ple.out" 2> /dev/null
erc=$?
sed '1,/^seq\t/d' "$dir/ple.out" > "$dir/ple.rows"
if [ "$erc" -eq 0 ] && [ "$(grep -c '^seq	tick	time	verb	who	job	node	thing	form	material	count	ml	owner	x	y	z$' "$dir/ple.out")" -eq 1 ] &&
    [ "$(wc -l < "$dir/ple.rows")" -gt 20 ] &&
    [ "$(awk -F '\t' '$1 != NR - 1 || NF != 16 { bad = 1 } END { print bad + 0 }' "$dir/ple.rows")" = 0 ] &&
    [ "$(awk -F '\t' 'NR > 1 && $2 < last { bad = 1 } { last = $2 } END { print bad + 0 }' "$dir/ple.rows")" = 0 ] &&
    [ "$(sed -n '/^map 31 9$/,/^seq/p' "$dir/ple.out" | sed -e '1d' -e '$d' | awk 'length($0) != 31 { bad = 1 } END { print NR, bad + 0 }')" = "9 0" ]
then
    pass plate-cli-events
else
    fail plate-cli-events "the table of events or the map is not as laid down"
fi

# The forms do not mix, and a flag that is no flag of the plate is
# refused by name with nothing on stdout.
pl_refused() {
    pl_want=$1
    shift
    "$BIN" "$@" < /dev/null > "$dir/plr.out" 2> "$dir/plr.err"
    [ $? -eq 1 ] && [ ! -s "$dir/plr.out" ] &&
        [ "$(sed -n '1p' "$dir/plr.err")" = "$pl_want" ]
}
rok=1
pl_refused "hamlet: --plate takes one of --ticks N and --days N" --plate || rok=0
pl_refused "hamlet: --plate takes one of --ticks N and --days N" --plate --ticks 4 --days 1 || rok=0
pl_refused "hamlet: --days, --map, --hash, --edition, --watch and --speed go with --plate" --days 1 || rok=0
pl_refused "hamlet: --days, --map, --hash, --edition, --watch and --speed go with --plate" --ticks 5 --hash || rok=0
pl_refused "hamlet: --plate cannot be combined with --replay, --time, --ppm, --cycle-stats or the frame dump" --plate --ticks 1 --time 5 || rok=0
pl_refused "hamlet: --plate cannot be combined with --replay, --time, --ppm, --cycle-stats or the frame dump" --plate --ticks 1 --replay || rok=0
pl_refused "hamlet: --plate cannot be combined with --replay, --time, --ppm, --cycle-stats or the frame dump" --plate --days 1 --at 5 || rok=0
pl_refused "hamlet: bad map, want W,H: 40" --plate --ticks 1 --map 40 || rok=0
pl_refused "hamlet: bad map, want W,H: 0,5" --plate --ticks 1 --map 0,5 || rok=0
pl_refused "hamlet: no such edition: e9" --plate --ticks 1 --edition e9 || rok=0
pl_refused "hamlet: --speed goes with --watch" --plate --ticks 1 --speed 2 || rok=0
pl_refused "hamlet: bad speed, want 1 to 1000: 0" --plate --ticks 1 --watch --speed 0 || rok=0
pl_refused "hamlet: missing value for --days" --plate --days || rok=0
pl_refused "hamlet: bad days: over 347222" --plate --days 347223 || rok=0
if [ "$rok" -eq 1 ]; then
    pass plate-cli-refusals
else
    fail plate-cli-refusals "a bad flag was taken, or not refused by name"
    cat "$dir/plr.err"
fi

# The batch runner's plate mode (design H.6). What it prints does not
# depend on -j; a row's state is the hash the command prints; with
# --ledger the three counts that must be 0 are 0 and the exit is 0.
bpok=1
"$BATCH" --mode plate --seeds 1..6 --days 2 --ledger --rows "$dir/bp1.tsv" \
    > "$dir/bp1.out" 2> "$dir/bp1.err" || bpok=0
"$BATCH" --mode plate --seeds 1..6 --days 2 --ledger -j 4 --rows "$dir/bp4.tsv" \
    > "$dir/bp4.out" 2> "$dir/bp4.err" || bpok=0
cmp -s "$dir/bp1.out" "$dir/bp4.out" && cmp -s "$dir/bp1.tsv" "$dir/bp4.tsv" || bpok=0
[ "$(wc -l < "$dir/bp1.err")" -eq 1 ] && grep -q -E "$BTCLOCK" "$dir/bp1.err" || bpok=0
[ "$(sed -n '1,8p' "$dir/bp1.out" | tr '\t\n' '  ')" = "mode plate seeds 1..6 days_per_seed 2 edition e1 stuck_k 100 osc_m 8 ledger on rows 6 " ] || bpok=0
# stopped, ledger and job-law counts stay 0. A founder may drop a
# haul under H3 when several go for the same stack; it chooses again
# next tick. The drop count is in the summary, not a break.
for k in stopped ledger_breaks missed_jobs stuck_with_job; do
    [ "$(awk -F '\t' -v k="$k" '$1 == k { print $2 }' "$dir/bp1.out")" = 0 ] || bpok=0
done
[ "$(awk -F '\t' '$1 == "ticks" { print $2 }' "$dir/bp1.out")" = 69120 ] || bpok=0
[ "$(sed -n '1p' "$dir/bp1.tsv")" = "# hamlet-batch rows, one line for each seed" ] || bpok=0
[ "$(grep -v '^#' "$dir/bp1.tsv" | awk -F '\t' 'NR == 2 { print $1, $2, $3, $4 }')" = \
    "1 11520 $(tr -d ' \t\r\n' < test/gold/plate-seed1-day2.state.sha256 2> /dev/null) 0" ] || bpok=0
[ "$(grep -v '^#' "$dir/bp1.tsv" | awk -F '\t' 'NR > 1 { n++ } NF != 40 { bad = 1 } END { print n, bad + 0 }')" = "6 0" ] || bpok=0
if [ "$bpok" -eq 1 ]; then
    pass plate-batch
else
    fail plate-batch "plate mode's rows or summary are not as laid down, or depend on -j"
    sed -n '1,3p' "$dir/bp1.err"
fi
bp_refused() {
    bp_want=$1
    shift
    "$BATCH" "$@" < /dev/null > "$dir/bpr.out" 2> "$dir/bpr.err"
    [ $? -eq 1 ] && [ ! -s "$dir/bpr.out" ] &&
        [ "$(sed -n '1p' "$dir/bpr.err")" = "$bp_want" ]
}
rok=1
bp_refused "hamlet-batch: not a flag of --mode plate: --cycles" --mode plate --cycles 3 || rok=0
bp_refused "hamlet-batch: not a flag of --mode plate: --set" --mode plate --set hp_start=3 || rok=0
bp_refused "hamlet-batch: unknown flag: --frob" --mode plate --frob 1 || rok=0
bp_refused "hamlet-batch: bad days: 0" --mode plate --days 0 || rok=0
bp_refused "hamlet-batch: bad seeds, want A..B: 5..2" --mode plate --seeds 5..2 || rok=0
bp_refused "hamlet-batch: bad -j, want 1 to 64: 65" --mode plate -j 65 || rok=0
bp_refused "hamlet-batch: no such edition: e9" --mode plate --seeds 1..1 --days 1 --edition e9 || rok=0
bp_refused "hamlet-batch: missing value for: --days" --mode plate --days || rok=0
bp_refused "hamlet-batch: cannot write: $dir/nodir/rows.tsv" --mode plate --seeds 1..1 --days 1 --rows "$dir/nodir/rows.tsv" || rok=0
if [ "$rok" -eq 1 ]; then
    pass plate-batch-refusals
else
    fail plate-batch-refusals "a bad flag was taken, or not refused by name"
    cat "$dir/bpr.err"
fi

# README 5.1, 5.9 and 5.10 for the plate's sources, as the old world's
# are held above. Nothing in them ends the process: no call spelled,
# and no such symbol wanted by the objects (athanor's chunk.c as the
# Makefile builds it, with NDEBUG). None keeps anything between calls
# but the tables, which hamlet_tables.c keeps as hamlet_defs.c does;
# none shares data under a name. None holds a fraction, and none asks
# the machine for a clock or a draw of its own.
pl_lib="hamlet_ground.c hamlet_path.c hamlet_plate_matter.c hamlet_matter.c hamlet_fell.c hamlet_hinge.c hamlet_skill.c hamlet_plate_work.c hamlet_plate.c hamlet_plate_tick.c hamlet_plate_text.c hamlet_tables.c"
stok=1
: > "$dir/plstatic"
for src in $pl_lib vendor/athanor/chunk.c; do
    [ -s "$src" ] || stok=0
    if [ "$src" != vendor/athanor/chunk.c ]; then
        grep -n -E "$ends" "$src" >> "$dir/plstatic"
        [ $? -eq 1 ] || stok=0
        grep -n -w -E 'float|double' "$src" >> "$dir/plstatic"
        [ $? -eq 1 ] || stok=0
        [ "$(shares "$src")" = 0 ] || stok=0
    fi
    if cc -std=c99 -D_POSIX_C_SOURCE=200809L -O2 -DNDEBUG -I. -c -o "$dir/pllib.o" "$src" \
        2> /dev/null && nm -u "$dir/pllib.o" > "$dir/pllib.sym"
    then
        awk '{ print $NF }' "$dir/pllib.sym" | grep -x -E \
            '_?exit|_Exit|quick_exit|abort|__assert_fail|__assert|rand|srand|random|srandom|drand48|time|clock|clock_gettime|gettimeofday|getpid' \
            >> "$dir/plstatic" && stok=0
    else
        stok=0
    fi
done
for src in hamlet_ground.c hamlet_path.c hamlet_plate_matter.c hamlet_matter.c hamlet_fell.c hamlet_hinge.c hamlet_skill.c hamlet_plate_work.c hamlet_plate.c hamlet_plate_tick.c hamlet_plate_text.c; do
    [ -z "$(keeps "$src")" ] || stok=0
done
[ "$(keeps hamlet_tables.c)" = "g_edition[HAMLET_TAB_MAX] g_form[HAMLET_TAB_MAX] g_loaded g_mark[HAMLET_TAB_MAX] g_marks g_nedition g_nform g_nmark g_nnode g_node[HAMLET_TAB_MAX] g_time g_verb[HAMLET_NDO] g_world " ] || stok=0
if [ "$stok" -eq 1 ]; then
    pass plate-static
else
    fail plate-static "a source of the plate can end the process, keeps something, or reads a clock"
    sed -n '1,6p' "$dir/plstatic"
fi
# The tables that are ahead of the design tree are the ones
# defs/SOURCE.md records under the request: fifteen files, each with
# the sha256 written there, so the record cannot go stale unseen.
dok=1
sed -n '/^## Request E1-01:/,/^## Request E1-01a:/p' defs/SOURCE.md |
    sed -n 's/^    \([0-9a-f]\{64\}\)  \([a-z.]*\)$/\1 \2/p' > "$dir/defs.rec"
[ "$(wc -l < "$dir/defs.rec")" -eq 15 ] || dok=0
while read -r dsha dname; do
    [ "$(sha256sum "defs/$dname" 2> /dev/null | cut -d ' ' -f 1)" = "$dsha" ] || dok=0
done < "$dir/defs.rec"
if [ "$dok" -eq 1 ]; then
    pass plate-defs-recorded
else
    fail plate-defs-recorded "defs/SOURCE.md does not record the tables as they are"
fi
# And the runner's plate mode compiles without a warning, as every
# source of the Makefile's does above.
if $hcc -I. -Itools -Werror -c -o "$dir/warn.o" tools/batch_plate.c 2> "$dir/plwarn.err" &&
    [ ! -s "$dir/plwarn.err" ]
then
    pass plate-no-warnings
else
    fail plate-no-warnings "tools/batch_plate.c warns"
    sed -n '1,6p' "$dir/plwarn.err"
fi

# Request E1-01a: the plate in the round. Two parts. The marks are a
# table of the plate's and are held above, with the tables; that they
# are recorded as ahead of the design tree is held here, as E1-01's
# are. The view is a tool that draws through sigl, a sibling house
# library that is not vendored: its checks run where sigl is built,
# at ../sigl or where $SIGL says, and are left out, with a line saying
# so, where it is not.
mok=1
sed -n '/^## Request E1-01a:/,$p' defs/SOURCE.md |
    sed -n 's/^    \([0-9a-f]\{64\}\)  \([a-z.]*\)$/\1 \2/p' > "$dir/marks.rec"
[ "$(wc -l < "$dir/marks.rec")" -eq 2 ] || mok=0
while read -r dsha dname; do
    [ "$(sha256sum "defs/$dname" 2> /dev/null | cut -d ' ' -f 1)" = "$dsha" ] || mok=0
done < "$dir/marks.rec"
if [ "$mok" -eq 1 ]; then
    pass marks-defs-recorded
else
    fail marks-defs-recorded "defs/SOURCE.md does not record the marks as they are"
fi

# The view (tools/plate_draw.c, tools/plate_view.c). test/view.c holds
# the drawing to figures worked by hand and to boards laid by hand:
#   geometry  where a point of the plate lands on a canvas: a tile is
#             its width across and half that deep, a metre of height
#             five eighths of it (mutant: a metre up is half a tile)
#   scale     a mark that grows is drawn with the share of its volume
#             that it holds (mutant: by area)
#   board     each face in its mark's colour and its light; the nearer
#             thing covers the farther (mutant: paint from the near
#             corner); a heap; what is held; a body at a tile's edge
#             (mutant: paint a body with the tile its middle is in)
#   silent    drawing changes nothing: the same state hash at every
#             tick as a plate nobody draws, and athanor holds the same
#             bytes (mutant: look into its box); and a plate drawn
#             twice is the same pixels
#   palette   every pixel of every frame is one of the palette's
#             colours, which is what sigl's gif target asks (mutant:
#             an antialiased face)
vw_sigl=${SIGL:-../sigl}
vw_c="tools/plate_draw.c hamlet_plate.c hamlet_plate_tick.c hamlet_plate_text.c hamlet_plate_matter.c hamlet_matter.c hamlet_fell.c hamlet_hinge.c hamlet_skill.c hamlet_plate_work.c hamlet_ground.c hamlet_path.c $tables_c $roll_c"
vw_ticks=1500
vw_pal="2880 48"
case $BIN in
    *sanitize*)
        vw_ticks=300
        vw_pal="960 48"
        ;;
esac
if [ ! -f "$vw_sigl/include/sigl.h" ] || [ ! -f "$vw_sigl/libsigl.a" ]; then
    echo "SKIP view-* (no built sigl at $vw_sigl)"
elif $pcc -I. -Itools -I"$vw_sigl/include" -o "$dir/view" test/view.c $vw_c \
        "$vw_sigl/libsigl.a" -lm 2> "$dir/view.cc" &&
    $pcc -I. -Itools -I"$vw_sigl/include" -o "$dir/hamlet-view" tools/plate_view.c \
        $vw_c "$vw_sigl/libsigl.a" -lm 2>> "$dir/view.cc"
then
    for m in geometry scale board texture fall; do
        if [ "$("$dir/view" "$m" 2> "$dir/view.err" | sed -n '1p')" = "$m 0" ]; then
            pass "view-$m"
        else
            fail "view-$m" "$(sed -n '1,3p' "$dir/view.err")"
        fi
    done
    [ "$("$dir/view" scale 2> /dev/null | sed -n '2p')" = "tried 3696" ] ||
        fail view-scale-tried "the plain search was not run"
    "$dir/view" silent 1 "$vw_ticks" > "$dir/view.silent" 2> "$dir/view.err"
    if [ "$(tr '\n' ' ' < "$dir/view.silent")" = "hash 0 chunks 0 twice 0 " ]; then
        pass view-silent
    else
        fail view-silent "$(tr '\n' ' ' < "$dir/view.silent") $(sed -n '1p' "$dir/view.err")"
    fi
    "$dir/view" palette 1 $vw_pal > "$dir/view.pal" 2> "$dir/view.err"
    if [ "$(pl_sum off-palette "$dir/view.pal")" = 0 ] &&
        [ "$(pl_sum frames "$dir/view.pal")" -gt 10 ] &&
        [ "$(pl_sum changed "$dir/view.pal")" -gt 5 ] &&
        [ "$(pl_sum colours "$dir/view.pal")" -le 256 ]
    then
        pass view-palette
    else
        fail view-palette "$(tr '\n' ' ' < "$dir/view.pal") $(sed -n '1p' "$dir/view.err")"
    fi

    # No rule of the view names a record: under the tables with every
    # node, form, material and kind renamed, and the marks with them,
    # the boards are drawn the same; and neither source holds a name.
    vnok=1
    [ "$(HAMLET_DEFS="$pl_tmp/named" "$dir/view" board 2> /dev/null)" = "board 0" ] || vnok=0
    : > "$dir/view.hits"
    for nm in $pl_names; do
        grep -n "\"$nm\"" tools/plate_draw.c tools/plate_draw.h tools/plate_view.c \
            >> "$dir/view.hits"
    done
    [ ! -s "$dir/view.hits" ] || vnok=0
    if [ "$vnok" -eq 1 ]; then
        pass view-names
    else
        fail view-names "the view knows a record by its name"
        sed -n '1,4p' "$dir/view.hits"
    fi

    # Two golds: the whole plate of seed 1 as it is made, and its
    # founding spot after a day. The geometry is whole numbers and
    # sigl's triangles are exact, so these move only with the look,
    # the plate or sigl's fill rule.
    if [ "$("$dir/view" frame 1 0 8 1280 720 2> /dev/null)" = "$(cat test/gold/plate-seed1.view.sha256 2> /dev/null)" ] &&
        [ "$("$dir/view" frame 1 5760 16 1280 720 2> /dev/null)" = "$(cat test/gold/plate-seed1-day1.view.sha256 2> /dev/null)" ]
    then
        pass view-gold
    else
        fail view-gold "a frame is not the one pinned"
    fi

    # Three golds of a tree going over (seed 1's first fell, tick 1757,
    # tree (-5, 2)): four ticks after the cut, and frame 3 of an
    # 8-frame glide two ticks after it; and tick 1942, where three
    # trees are going over among standing ones and the bar must be
    # painted with the nearer of its two ends' columns. They move with
    # the fall, the look or the plate. Every other frame of view-gold
    # is a tick at which no tree is going over, and does not move with
    # the fall.
    if [ "$("$dir/view" frame-at 1 1762 48 720 480 -5 2 0 0 1 2> /dev/null)" = "$(cat test/gold/plate-seed1-fall.view.sha256 2> /dev/null)" ] &&
        [ "$("$dir/view" frame-at 1 1760 48 720 480 -5 2 3 8 1 2> /dev/null)" = "$(cat test/gold/plate-seed1-fall-glide.view.sha256 2> /dev/null)" ] &&
        [ "$("$dir/view" frame-at 1 1942 32 960 540 0 -10 0 0 1 2> /dev/null)" = "$(cat test/gold/plate-seed1-fall-order.view.sha256 2> /dev/null)" ]
    then
        pass view-fall-gold
    else
        fail view-fall-gold "a frame of a tree going over is not the one pinned"
    fi

    # The command. A stream of frames is P6 pictures back to back, one
    # as the plate is made and one after every --every ticks, the same
    # bytes on a second run; a file holds the last of them; the shared
    # canvas is sigl's file, made at the size asked for where there is
    # none, with a present for each frame; a GIF is one.
    vcok=1
    vw_frame=$((15 + 320 * 200 * 3))
    "$dir/hamlet-view" --seed 1 --ticks 8 --every 4 --tile 8 -s 320x200 -o ppm:- \
        > "$dir/view.ppms" 2> "$dir/view.err" || vcok=0
    "$dir/hamlet-view" --seed 1 --ticks 8 --every 4 --tile 8 -s 320x200 -o ppm:- \
        > "$dir/view.ppms2" 2> /dev/null || vcok=0
    [ ! -s "$dir/view.err" ] || vcok=0
    [ "$(wc -c < "$dir/view.ppms")" -eq $((3 * vw_frame)) ] || vcok=0
    [ "$(head -c 15 "$dir/view.ppms" | tr '\n' ' ')" = "P6 320 200 255 " ] || vcok=0
    cmp -s "$dir/view.ppms" "$dir/view.ppms2" || vcok=0
    "$dir/hamlet-view" --seed 1 --ticks 8 --every 4 --tile 8 -s 320x200 \
        -o "ppm:$dir/view.last.ppm" > "$dir/view.out" 2> /dev/null || vcok=0
    [ ! -s "$dir/view.out" ] || vcok=0
    tail -c "$vw_frame" "$dir/view.ppms" | cmp -s - "$dir/view.last.ppm" || vcok=0
    rm -f "$dir/view.canvas"
    "$dir/hamlet-view" --seed 1 --ticks 8 --every 4 --speed 1000 --tile 8 -s 320x200 \
        -o "shm:$dir/view.canvas" > /dev/null 2> "$dir/view.err" || vcok=0
    [ "$(head -c 4 "$dir/view.canvas" 2> /dev/null)" = "SIGL" ] || vcok=0
    # 64 bytes of header and 200 rows of 320 * 4 bytes; seq, the
    # eighth word of the header, is 3: one bump a frame.
    [ "$(wc -c < "$dir/view.canvas" 2> /dev/null)" -eq $((64 + 200 * 1280)) ] || vcok=0
    [ "$(od -A n -t u4 -j 28 -N 4 "$dir/view.canvas" 2> /dev/null | tr -d ' ')" = 3 ] || vcok=0
    "$dir/hamlet-view" --seed 1 --ticks 8 --every 4 --tile 8 -s 320x200 \
        -o "gif:$dir/view.gif" > /dev/null 2> /dev/null || vcok=0
    [ "$(head -c 6 "$dir/view.gif" 2> /dev/null)" = "GIF89a" ] || vcok=0
    "$dir/hamlet-view" --seed 1 --ticks 8 --every 4 --delay 240 --loop --tile 8 \
        -s 320x200 -o "gif:$dir/view-loop.gif" > /dev/null 2> "$dir/view.loop.err" || vcok=0
    [ "$(head -c 6 "$dir/view-loop.gif" 2> /dev/null)" = "GIF89a" ] || vcok=0
    if grep -q reset "$dir/view.loop.err"; then
        vcok=0
    fi
    # --frames-per-tick 1 is the default: the same bytes as omitting it.
    "$dir/hamlet-view" --seed 1 --ticks 8 --every 4 --frames-per-tick 1 --tile 8         -s 320x200 -o "gif:$dir/view-f1.gif" > /dev/null 2> /dev/null || vcok=0
    cmp -s "$dir/view.gif" "$dir/view-f1.gif" || vcok=0
    # --from N draws only from tick N on, every --every after it: the
    # same bytes as the tail of the whole run; 0 is the whole run.
    "$dir/hamlet-view" --seed 1 --ticks 8 --every 4 --from 4 --tile 8 -s 320x200 -o ppm:- \
        > "$dir/view.from" 2> /dev/null || vcok=0
    tail -c $((2 * vw_frame)) "$dir/view.ppms" | cmp -s - "$dir/view.from" || vcok=0
    "$dir/hamlet-view" --seed 1 --ticks 8 --every 4 --from 0 --tile 8 -s 320x200 -o ppm:- \
        > "$dir/view.from0" 2> /dev/null || vcok=0
    cmp -s "$dir/view.ppms" "$dir/view.from0" || vcok=0
    "$dir/hamlet-view" --seed 1 --ticks 8 --every 4 --from 6 --tile 8 -s 320x200 -o ppm:- \
        > "$dir/view.from6" 2> /dev/null || vcok=0
    [ "$(wc -c < "$dir/view.from6")" -eq "$vw_frame" ] || vcok=0
    "$dir/hamlet-view" --help > "$dir/view.help" 2> /dev/null || vcok=0
    [ "$(sed -n '1p' "$dir/view.help")" = "usage: hamlet-view [--seed N] (--ticks N | --days N) [--every N] [--speed N]" ] || vcok=0
    if [ "$vcok" -eq 1 ]; then
        pass view-cli
    else
        fail view-cli "the command's frames are not as laid down"
        sed -n '1,3p' "$dir/view.err"
    fi

    # The shared canvas is frame's to replace: it makes a new file at
    # a new size and puts it in the old one's place. A writer that is
    # running follows it, as backdrop does: here a canvas is made, the
    # command presents into it, a second canvas of another size takes
    # its place while the command runs, and frames arrive in that one
    # too, drawn at its size (mutant: never look at the inode again).
    vfok=1
    rm -f "$dir/view.live"
    "$dir/view" canvas "$dir/view.live" 200 120 2> /dev/null || vfok=0
    "$dir/hamlet-view" --seed 1 --ticks 32 --every 4 --speed 2 --tile 8 \
        -o "shm:$dir/view.live" > /dev/null 2> "$dir/view.err" &
    vw_pid=$!
    vw_try=0
    while [ "$vw_try" -lt 40 ] &&
        [ "$("$dir/view" canvas-seq "$dir/view.live" 2> /dev/null | cut -d ' ' -f 1)" = 0 ]
    do
        sleep 0.1 2> /dev/null || sleep 1
        vw_try=$((vw_try + 1))
    done
    [ "$("$dir/view" canvas-seq "$dir/view.live" 2> /dev/null | cut -d ' ' -f 2-)" = "200 120" ] || vfok=0
    "$dir/view" canvas "$dir/view.live" 300 180 2> /dev/null || vfok=0
    wait "$vw_pid" || vfok=0
    vw_seq=$("$dir/view" canvas-seq "$dir/view.live" 2> /dev/null)
    [ "${vw_seq#* }" = "300 180" ] && [ "${vw_seq%% *}" -ge 1 ] 2> /dev/null || vfok=0
    if [ "$vfok" -eq 1 ]; then
        pass view-follows
    else
        fail view-follows "a canvas put in the old one's place got no frame: $vw_seq"
        sed -n '1,3p' "$dir/view.err"
    fi

    vw_refused() {
        vw_want=$1
        shift
        "$dir/hamlet-view" "$@" < /dev/null > "$dir/vwr.out" 2> "$dir/vwr.err"
        [ $? -eq 1 ] && [ ! -s "$dir/vwr.out" ] &&
            [ "$(sed -n '1p' "$dir/vwr.err")" = "$vw_want" ]
    }
    vrok=1
    vw_refused "hamlet-view: takes one of --ticks N and --days N" -o "ppm:$dir/x.ppm" || vrok=0
    vw_refused "hamlet-view: takes one of --ticks N and --days N" --ticks 1 --days 1 || vrok=0
    vw_refused "hamlet-view: unknown flag: --scry" --ticks 1 --scry 4 || vrok=0
    vw_refused "hamlet-view: unexpected operand: 5" 5 || vrok=0
    vw_refused "hamlet-view: missing value for: --tile" --ticks 1 --tile || vrok=0
    vw_refused "hamlet-view: bad tile, want 8 to 128 in eights: 12" --ticks 1 --tile 12 || vrok=0
    vw_refused "hamlet-view: bad tile, want 8 to 128 in eights: 136" --ticks 1 --tile 136 || vrok=0
    vw_refused "hamlet-view: bad every, want 1 to 1000000 ticks: 0" --ticks 1 --every 0 || vrok=0
    vw_refused "hamlet-view: bad from: past the last tick" --ticks 4 --from 5 -o "ppm:$dir/x.ppm" || vrok=0
    vw_refused "hamlet-view: bad from: x" --ticks 4 --from x -o "ppm:$dir/x.ppm" || vrok=0
    vw_refused "hamlet-view: bad speed, want 1 to 1000: 1001" --ticks 1 --speed 1001 || vrok=0
    vw_refused "hamlet-view: bad delay, want 20 to 60000 ms: 19" --ticks 1 --delay 19 || vrok=0
    vw_refused "hamlet-view: bad delay, want 20 to 60000 ms: 60001" --ticks 1 --delay 60001 || vrok=0
    vw_refused "hamlet-view: bad frames-per-tick, want 1 to 32: 0" --ticks 1 --frames-per-tick 0 || vrok=0
    vw_refused "hamlet-view: bad frames-per-tick, want 1 to 32: 33" --ticks 1 --frames-per-tick 33 || vrok=0
    vw_refused "hamlet-view: bad size, want WxH: 640" --ticks 1 -s 640 || vrok=0
    vw_refused "hamlet-view: bad place, want X,Y: 3" --ticks 1 --at 3 || vrok=0
    vw_refused "hamlet-view: bad hint, want ppm:-, ppm:PATH, shm:, shm:PATH or gif:PATH: window:" --ticks 1 -o window: || vrok=0
    vw_refused "hamlet-view: bad hint, want ppm:-, ppm:PATH, shm:, shm:PATH or gif:PATH: out.ppm" --ticks 1 -o out.ppm || vrok=0
    vw_refused "hamlet-view: no such edition: e9" --ticks 1 --edition e9 -o "ppm:$dir/x.ppm" || vrok=0
    vw_refused "hamlet-view: cannot open the surface: ppm:$dir/no/such/x.ppm" --ticks 1 -o "ppm:$dir/no/such/x.ppm" || vrok=0
    # Marks that are not there are refused by name, and the plate's
    # own command does not need them.
    HAMLET_DEFS="$dir/tables_bare" "$dir/hamlet-view" --ticks 1 -o "ppm:$dir/x.ppm" \
        > "$dir/vwr.out" 2> "$dir/vwr.err"
    [ $? -eq 1 ] && [ ! -s "$dir/vwr.out" ] &&
        grep -q 'cannot open .*marks.txt' "$dir/vwr.err" &&
        [ "$(sed -n '$p' "$dir/vwr.err")" = "hamlet-view: failed to load defs" ] || vrok=0
    HAMLET_DEFS="$dir/tables_bare" "$BIN" --plate --ticks 4 > /dev/null 2>&1 || vrok=0
    if [ "$vrok" -eq 1 ]; then
        pass view-cli-refusals
    else
        fail view-cli-refusals "a bad flag was taken, or not refused by name"
        cat "$dir/vwr.err"
    fi

    # README 5.1 and 5.9 for the drawing, as for the plate: it cannot
    # end the process, keeps nothing between calls, holds no fraction
    # and asks the machine for no clock and no draw. The command may
    # read the clock, to keep its pace, and that is all of it that
    # does. And both compile without a warning.
    vsok=1
    grep -n -E "$ends" tools/plate_draw.c > "$dir/view.static"
    [ $? -eq 1 ] || vsok=0
    grep -n -w -E 'float|double' tools/plate_draw.c >> "$dir/view.static"
    [ $? -eq 1 ] || vsok=0
    [ -z "$(keeps tools/plate_draw.c)" ] || vsok=0
    if cc -std=c99 -D_POSIX_C_SOURCE=200809L -O2 -DNDEBUG -I. -Itools -I"$vw_sigl/include" \
        -c -o "$dir/vwlib.o" tools/plate_draw.c 2> /dev/null &&
        nm -u "$dir/vwlib.o" > "$dir/vwlib.sym"
    then
        awk '{ print $NF }' "$dir/vwlib.sym" | grep -x -E \
            '_?exit|_Exit|quick_exit|abort|__assert_fail|__assert|rand|srand|random|srandom|drand48|time|clock|clock_gettime|gettimeofday|getpid|sin|cos|sqrt|cbrt|pow' \
            >> "$dir/view.static" && vsok=0
        [ "$(nm "$dir/vwlib.o" | awk 'NF == 3 && $2 ~ /^[BDCGS]$/ { n++ } END { print n + 0 }')" = 0 ] || vsok=0
    else
        vsok=0
    fi
    $hcc -DNDEBUG -I. -Itools -I"$vw_sigl/include" -Werror -c -o "$dir/vwwarn.o" \
        tools/plate_draw.c 2> "$dir/vwwarn.err" || vsok=0
    $hcc -DNDEBUG -I. -Itools -I"$vw_sigl/include" -Werror -c -o "$dir/vwwarn.o" \
        tools/plate_view.c 2>> "$dir/vwwarn.err" || vsok=0
    [ ! -s "$dir/vwwarn.err" ] || vsok=0
    if [ "$vsok" -eq 1 ]; then
        pass view-static
    else
        fail view-static "the drawing can end the process, keeps something, holds a fraction, or warns"
        sed -n '1,6p' "$dir/view.static" "$dir/vwwarn.err"
    fi
else
    for m in geometry scale board texture fall silent palette names gold fall-gold cli follows cli-refusals static; do
        fail "view-$m" "harness did not compile"
    done
    sed -n '1,6p' "$dir/view.cc"
fi


# Matter core (counts, neighbour-update falls, item layer, fall heading).
# Not linked into bin/hamlet. Integer math, C99.
matter_src="hamlet_matter.c hamlet_fell.c hamlet_hinge.c hamlet_roll.c"
if [ -f hamlet_matter.c ] && [ -f hamlet_fell.c ] && [ -f hamlet_hinge.c ] && [ -f test/matter.c ]; then
    matter_ok=1
    if $hcc -I. -Werror -o "$dir/matter" test/matter.c $matter_src
    then
        for tname in fill layout convert fall fall-det items carry fell-heading hinge; do
            if "$dir/matter" "$tname"
            then
                pass "matter-$tname"
            else
                fail "matter-$tname" "case failed"
                matter_ok=0
            fi
        done
    else
        for tname in fill layout convert fall fall-det items carry fell-heading hinge; do
            fail "matter-$tname" "harness did not compile"
        done
        matter_ok=0
        sed -n '1,8p' "$dir/matter.cc" 2>/dev/null
        $hcc -I. -Werror -o "$dir/matter" test/matter.c $matter_src 2>&1 | sed -n '1,8p'
    fi
    msok=1
    : > "$dir/matter.static"
    grep -n -w -E 'float|double' hamlet_matter.c hamlet_fell.c hamlet_hinge.c hamlet_skill.c hamlet_plate_work.c hamlet_plate_matter.c hamlet_matter.h hamlet_fell.h hamlet_hinge.h hamlet_skill.h test/matter.c \
        >> "$dir/matter.static" && msok=0
    if [ "$msok" -eq 1 ] && [ "$matter_ok" -eq 1 ]; then
        pass matter-static
    else
        fail matter-static "the matter core holds a fraction, warns, or its tests failed to build"
        sed -n '1,6p' "$dir/matter.static"
    fi
fi

# H2: the plate's matter grid, surface and falls.
if [ -f test/plate_matter.c ] && [ -f hamlet_plate_matter.c ]; then
    if $hcc -I. -Werror -o "$dir/plate_matter" test/plate_matter.c $plate_c -lm
    then
        if "$dir/plate_matter"
        then
            pass plate-matter
        else
            fail plate-matter "case failed"
        fi
    else
        fail plate-matter "harness did not compile"
        $hcc -I. -Werror -o "$dir/plate_matter" test/plate_matter.c $plate_c -lm 2>&1 | sed -n "1,8p"
    fi
fi

# H3: PF2e skill ranks (placeholder names), Adaptable, job grants.
if [ -f hamlet_skill.c ] && [ -f test/skill.c ]; then
    if $hcc -I. -Werror -o "$dir/skill" test/skill.c hamlet_skill.c
    then
        if "$dir/skill" all
        then
            pass skill-ranks
        else
            fail skill-ranks "case failed"
        fi
    else
        fail skill-ranks "harness did not compile"
        $hcc -I. -Werror -o "$dir/skill" test/skill.c hamlet_skill.c 2>&1 | sed -n "1,8p"
    fi
    : > "$dir/skill.static"
    if grep -n -w -E 'float|double' hamlet_skill.c hamlet_skill.h test/skill.c >> "$dir/skill.static"
    then
        fail skill-static "the skill module holds a fraction"
        sed -n '1,6p' "$dir/skill.static"
    else
        pass skill-static
    fi
fi

# H4a: INTERIM Lucky ranks and the classed-roll hook. Nobody is granted it.
if [ -f test/lucky.c ]; then
    if $hcc -I. -Werror -o "$dir/lucky" test/lucky.c hamlet_roll.c
    then
        if "$dir/lucky"
        then
            pass lucky
        else
            fail lucky "case failed"
        fi
    else
        fail lucky "harness did not compile"
        $hcc -I. -Werror -o "$dir/lucky" test/lucky.c hamlet_roll.c 2>&1 | sed -n "1,8p"
    fi
    : > "$dir/lucky.static"
    if grep -n -w -E 'float|double' hamlet_roll.c hamlet_roll.h test/lucky.c >> "$dir/lucky.static"
    then
        fail lucky-static "the Lucky hook holds a fraction"
        sed -n '1,6p' "$dir/lucky.static"
    else
        pass lucky-static
    fi
fi

# H3: construction, mining, felling, fishing, planting on a board.
if [ -f test/plate_features.c ] && [ -f hamlet_plate_work.c ]; then
    if $hcc -I. -Werror -o "$dir/plate_features" test/plate_features.c $plate_c -lm
    then
        if "$dir/plate_features"
        then
            pass plate-features
        else
            fail plate-features "case failed"
        fi
    else
        fail plate-features "harness did not compile"
        $hcc -I. -Werror -o "$dir/plate_features" test/plate_features.c $plate_c -lm 2>&1 | sed -n "1,8p"
    fi
fi

# The walk rate future movement animations sync to, and the integer
# pose between two ticks. The tick itself is unchanged.
if [ -f test/plate_glide.c ]; then
    if $hcc -I. -Werror -o "$dir/plate_glide" test/plate_glide.c $plate_c -lm
    then
        if "$dir/plate_glide"
        then
            pass plate-glide
        else
            fail plate-glide "case failed"
        fi
    else
        fail plate-glide "harness did not compile"
        $hcc -I. -Werror -o "$dir/plate_glide" test/plate_glide.c $plate_c -lm 2>&1 | sed -n "1,8p"
    fi
fi

# A felled tree's fall: the stepper against a plain integration and
# libm, and the plate's record of each cut against the events. The
# tick is unchanged: the record is no state.
if [ -f test/plate_fall.c ]; then
    if $hcc -I. -Werror -o "$dir/plate_fall" test/plate_fall.c $plate_c -lm
    then
        if "$dir/plate_fall"
        then
            pass plate-fall
        else
            fail plate-fall "case failed"
        fi
    else
        fail plate-fall "harness did not compile"
        $hcc -I. -Werror -o "$dir/plate_fall" test/plate_fall.c $plate_c -lm 2>&1 | sed -n "1,8p"
    fi
fi

# The demo's end state: a full stockpile that cannot grow, and every
# creature idle with nothing to do. The tick is unchanged.
if [ -f test/plate_halt.c ]; then
    if $hcc -I. -Werror -o "$dir/plate_halt" test/plate_halt.c $plate_c -lm
    then
        if "$dir/plate_halt"
        then
            pass plate-halt
        else
            fail plate-halt "case failed"
        fi
    else
        fail plate-halt "harness did not compile"
        $hcc -I. -Werror -o "$dir/plate_halt" test/plate_halt.c $plate_c -lm 2>&1 | sed -n "1,8p"
    fi
fi


echo "== $p pass, $f fail"
[ "$f" -eq 0 ]
